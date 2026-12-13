#include "SampleScanner.h"

namespace sampledicer
{

SampleScanner& SampleScanner::getInstance()
{
    static SampleScanner instance;
    return instance;
}

SampleScanner::SampleScanner()
    : juce::Thread("SampleDicerSampleScanner"),
      database(SampleDatabase::getInstance())
{
    startThread(juce::Thread::Priority::normal);
}

SampleScanner::SampleScanner(SampleDatabase& databaseToUse)
    : juce::Thread("SampleDicerSampleScanner"),
      database(databaseToUse)
{
    startThread(juce::Thread::Priority::normal);
}

SampleScanner::~SampleScanner()
{
    stopThread(5000);
}

void SampleScanner::addListener(Listener* l)
{
    listeners.add(l);
}

void SampleScanner::removeListener(Listener* l)
{
    listeners.remove(l);
}

void SampleScanner::startScan(int rootId)
{
    {
        const juce::ScopedLock sl(queueLock);
        const auto enqueue = [this](int id)
        {
            if (id >= 0 && queuedRoots.insert(id).second)
                rootQueue.push(id);
        };

        if (rootId == -1)
        {
            for (const auto& r : database.getConnectedRoots())
                enqueue(r.id);
        }
        else
        {
            enqueue(rootId);
        }
    }

    scanning.store(true);
    cancelRequested.store(false, std::memory_order_release);
    wakeEvent.signal();
}

void SampleScanner::cancelScan()
{
    cancelRequested.store(true, std::memory_order_release);
    {
        const juce::ScopedLock sl(queueLock);
        while (!rootQueue.empty())
            rootQueue.pop();
        queuedRoots.clear();
    }
    wakeEvent.signal();
}

juce::String SampleScanner::getCurrentFolder() const
{
    const juce::ScopedLock sl(pathLock);
    return currentDirName;
}

void SampleScanner::notifyScanStarted(int rootId, const juce::String& name)
{
    juce::MessageManager::callAsync([this, rootId, name]()
    {
        listeners.call([rootId, name](Listener& l) { l.scanStarted(rootId, name); });
    });
}

void SampleScanner::notifyScanProgress(int rootId, int files, float prog, const juce::String& dir)
{
    juce::MessageManager::callAsync([this, rootId, files, prog, dir]()
    {
        listeners.call([rootId, files, prog, dir](Listener& l) { l.scanProgress(rootId, files, prog, dir); });
    });
}

void SampleScanner::notifyScanFailed(int rootId, const juce::String& error)
{
    juce::MessageManager::callAsync([this, rootId, error]()
    {
        listeners.call([rootId, error](Listener& l) { l.scanFailed(rootId, error); });
    });
}

void SampleScanner::notifyScanFinished(int rootId, int totalFiles, int totalFolders, bool cancelled)
{
    juce::MessageManager::callAsync([this, rootId, totalFiles, totalFolders, cancelled]()
    {
        listeners.call([rootId, totalFiles, totalFolders, cancelled](Listener& l) { l.scanFinished(rootId, totalFiles, totalFolders, cancelled); });
    });
}

void SampleScanner::notifyAllScansFinished()
{
    juce::MessageManager::callAsync([this]()
    {
        listeners.call([](Listener& l) { l.allScansFinished(); });
    });
}

void SampleScanner::run()
{
    while (!threadShouldExit())
    {
        int rootId = -1;
        {
            const juce::ScopedLock sl(queueLock);
            if (rootQueue.empty())
            {
                if (scanning.exchange(false))
                    notifyAllScansFinished();

                wakeEvent.wait(250);
                continue;
            }
            rootId = rootQueue.front();
            rootQueue.pop();
            queuedRoots.erase(rootId);
        }

        cancelRequested.store(false, std::memory_order_release);

        RootFolderRecord root;
        if (! database.getRootById(rootId, root))
            continue;

        juce::File rootDir(root.path);
        if (!rootDir.isDirectory())
            continue;

        notifyScanStarted(rootId, root.name);

        std::vector<FolderRecord> stagedFolders;
        std::vector<FileRecord> stagedFiles;
        std::vector<juce::File> dirsToScan;
        dirsToScan.push_back(rootDir);

        int totalFilesCount = 0;
        int totalFoldersCount = 0;
        int64_t lastNotifyTime = juce::Time::currentTimeMillis();
        bool wasCancelled = false;

        while (!dirsToScan.empty() && !threadShouldExit() && !cancelRequested.load(std::memory_order_acquire))
        {
            juce::File curDir = dirsToScan.back();
            dirsToScan.pop_back();

            ++totalFoldersCount;

            {
                const juce::ScopedLock sl(pathLock);
                currentDirName = curDir.getFileName();
            }

            juce::Array<juce::File> subDirs;
            juce::Array<juce::File> audioFiles;

            curDir.findChildFiles(subDirs, juce::File::findDirectories, false);
            curDir.findChildFiles(audioFiles, juce::File::findFiles, false, SampleDatabase::supportedAudioWildcard());

            const auto parentPath = curDir.getParentDirectory().getFullPathName();

            FolderRecord folderRecord;
            folderRecord.rootId = rootId;
            folderRecord.path = curDir.getFullPathName();
            folderRecord.parentPath = parentPath;
            folderRecord.name = curDir.getFileName();
            folderRecord.fileCount = audioFiles.size();
            folderRecord.subfolderCount = subDirs.size();
            stagedFolders.push_back(folderRecord);

            for (const auto& f : audioFiles)
            {
                if (threadShouldExit() || cancelRequested.load(std::memory_order_acquire))
                {
                    wasCancelled = true;
                    break;
                }

                FileRecord fileRecord;
                fileRecord.rootId = rootId;
                fileRecord.folderPath = curDir.getFullPathName();
                fileRecord.filePath = f.getFullPathName();
                fileRecord.name = f.getFileName();
                fileRecord.ext = f.getFileExtension();
                fileRecord.size = f.getSize();
                fileRecord.modTime = f.getLastModificationTime().toMilliseconds();
                stagedFiles.push_back(fileRecord);
                ++totalFilesCount;
            }

            if (wasCancelled)
                break;

            for (const auto& sd : subDirs)
                if (! sd.isSymbolicLink())
                    dirsToScan.push_back(sd);

            filesFound.store(totalFilesCount);

            const int64_t now = juce::Time::currentTimeMillis();
            if (now - lastNotifyTime >= 100)
            {
                lastNotifyTime = now;
                notifyScanProgress(rootId, totalFilesCount, 0.0f, curDir.getFileName());
            }
        }

        if (threadShouldExit())
            break;

        if (wasCancelled || cancelRequested.load(std::memory_order_acquire))
        {
            notifyScanFinished(rootId, totalFilesCount, totalFoldersCount, true);
            continue;
        }

        if (! database.publishScan(rootId, stagedFolders, stagedFiles, totalFilesCount, totalFoldersCount,
                                   juce::Time::currentTimeMillis()))
        {
            notifyScanFailed(rootId, "The sample index could not be updated. The previous index is still active.");
            continue;
        }

        notifyScanFinished(rootId, totalFilesCount, totalFoldersCount, false);
    }

    scanning.store(false);
    notifyAllScansFinished();
    wakeEvent.signal();
}

} // namespace sampledicer
