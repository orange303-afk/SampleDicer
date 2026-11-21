#include <juce_core/juce_core.h>

#include "Database/SampleDatabase.h"
#include "Database/SampleScanner.h"

namespace
{
sampledicer::FolderRecord makeFolder(const juce::File& folder, int fileCount = 0)
{
    sampledicer::FolderRecord record;
    record.path = folder.getFullPathName();
    record.parentPath = folder.getParentDirectory().getFullPathName();
    record.name = folder.getFileName();
    record.fileCount = fileCount;
    return record;
}

sampledicer::FileRecord makeFile(const juce::File& file, int rootId)
{
    sampledicer::FileRecord record;
    record.rootId = rootId;
    record.folderPath = file.getParentDirectory().getFullPathName();
    record.filePath = file.getFullPathName();
    record.name = file.getFileName();
    record.ext = file.getFileExtension();
    return record;
}

void writeEmptyFiles(const juce::File& folder, const juce::String& prefix, int count)
{
    folder.createDirectory();
    for (int i = 0; i < count; ++i)
        folder.getChildFile(prefix + juce::String(i) + ".wav").create();
}

bool waitUntil(const std::function<bool()>& condition, int timeoutMs = 20000)
{
    const auto start = juce::Time::currentTimeMillis();
    while (juce::Time::currentTimeMillis() - start < timeoutMs)
    {
        if (condition())
            return true;
        juce::Thread::sleep(5);
    }

    return condition();
}
} // namespace

class DatabaseScanTests final : public juce::UnitTest
{
public:
    DatabaseScanTests() : juce::UnitTest("DatabaseScan", "DatabaseScan") {}

    void runTest() override
    {
        testPublishReplacesOnlyItsRoot();
        testFailedPublishKeepsOldIndex();
        testWildcardsAreSearchLiterally();
        testOverlappingRootsKeepForeignRows();
        testCancelKeepsPublishedIndex();
    }

private:
    void testPublishReplacesOnlyItsRoot()
    {
        beginTest("Publishing a scan replaces only that root's rows");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();

        const auto rootAFolder = folder.getChildFile("rootA");
        const auto rootBFolder = folder.getChildFile("rootB");
        rootAFolder.createDirectory();
        rootBFolder.createDirectory();

        sampledicer::SampleDatabase db(folder.getChildFile("library.db"));
        const auto rootA = db.addConnectedRoot(rootAFolder);
        const auto rootB = db.addConnectedRoot(rootBFolder);
        expect(rootA > 0);
        expect(rootB > 0);

        const auto folderA = rootAFolder.getChildFile("one");
        const auto folderB = rootBFolder.getChildFile("two");
        const auto fileA = folderA.getChildFile("a.wav");
        const auto fileB = folderB.getChildFile("b.wav");

        expect(db.publishScan(rootA, { makeFolder(folderA, 1) }, { makeFile(fileA, rootA) }, 1, 1, 10));
        expect(db.publishScan(rootB, { makeFolder(folderB, 1) }, { makeFile(fileB, rootB) }, 1, 1, 20));

        expectEquals(static_cast<int>(db.getFilesInFolder(folderA.getFullPathName()).size()), 1);
        expectEquals(static_cast<int>(db.getFilesInFolder(folderB.getFullPathName()).size()), 1);
    }

    void testFailedPublishKeepsOldIndex()
    {
        beginTest("A failed publish leaves the previous index untouched");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();

        const auto rootFolder = folder.getChildFile("root");
        rootFolder.createDirectory();

        sampledicer::SampleDatabase db(folder.getChildFile("library.db"));
        const auto root = db.addConnectedRoot(rootFolder);
        expect(root > 0);

        const auto scannedFolder = rootFolder.getChildFile("scanned");
        const auto scannedFile = scannedFolder.getChildFile("keep.wav");
        expect(db.publishScan(root, { makeFolder(scannedFolder, 1) }, { makeFile(scannedFile, root) }, 1, 1, 10));

        // Foreign key violation: the root id does not exist.
        const auto badFile = rootFolder.getChildFile("bad.wav");
        expect(! db.publishScan(99999, { makeFolder(scannedFolder, 1) }, { makeFile(badFile, 99999) }, 1, 1, 20));

        expectEquals(static_cast<int>(db.getFilesInFolder(scannedFolder.getFullPathName()).size()), 1);
    }

    void testWildcardsAreSearchLiterally()
    {
        beginTest("LIKE wildcards in a search query are escaped");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();

        const auto rootFolder = folder.getChildFile("root");
        rootFolder.createDirectory();
        const auto scannedFolder = rootFolder.getChildFile("files");

        sampledicer::SampleDatabase db(folder.getChildFile("library.db"));
        const auto root = db.addConnectedRoot(rootFolder);
        expect(root > 0);

        const auto percentFile = scannedFolder.getChildFile("a%b.wav");
        const auto underscoreFile = scannedFolder.getChildFile("a_b.wav");
        const auto plainFile = scannedFolder.getChildFile("axb.wav");

        expect(db.publishScan(root,
                              { makeFolder(scannedFolder, 3) },
                              { makeFile(percentFile, root), makeFile(underscoreFile, root), makeFile(plainFile, root) },
                              3, 1, 10));

        expectEquals(static_cast<int>(db.searchFiles("a%b").size()), 1);
        expectEquals(static_cast<int>(db.searchFiles("a_b").size()), 1);
        expectEquals(static_cast<int>(db.searchFiles("a").size()), 3);
    }

    void testOverlappingRootsKeepForeignRows()
    {
        beginTest("A nested root does not delete unrelated rows of its parent");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();

        const auto parentFolder = folder.getChildFile("parent");
        const auto nestedFolder = parentFolder.getChildFile("nested");
        nestedFolder.createDirectory();

        sampledicer::SampleDatabase db(folder.getChildFile("library.db"));
        const auto parentRoot = db.addConnectedRoot(parentFolder);
        const auto nestedRoot = db.addConnectedRoot(nestedFolder);
        expect(parentRoot > 0);
        expect(nestedRoot > 0);

        const auto parentOnlyFolder = parentFolder.getChildFile("parentOnly");
        const auto sharedFolder = nestedFolder.getChildFile("shared");
        const auto parentOnlyFile = parentOnlyFolder.getChildFile("parent.wav");
        const auto sharedFile = sharedFolder.getChildFile("shared.wav");

        expect(db.publishScan(parentRoot,
                              { makeFolder(parentOnlyFolder, 1), makeFolder(sharedFolder, 1) },
                              { makeFile(parentOnlyFile, parentRoot), makeFile(sharedFile, parentRoot) },
                              2, 2, 10));

        expect(db.publishScan(nestedRoot,
                              { makeFolder(sharedFolder, 1) },
                              { makeFile(sharedFile, nestedRoot) },
                              1, 1, 20));

        expectEquals(static_cast<int>(db.getFilesInFolder(parentOnlyFolder.getFullPathName()).size()), 1);
        expectEquals(static_cast<int>(db.getFilesInFolder(sharedFolder.getFullPathName()).size()), 1);
    }

    void testCancelKeepsPublishedIndex()
    {
        beginTest("Cancelling a scan keeps the previously published index");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();

        const auto rootFolder = folder.getChildFile("root");
        writeEmptyFiles(rootFolder, "sample", 4000);
        const auto keepFolder = folder.getChildFile("keep");
        keepFolder.createDirectory();

        sampledicer::SampleDatabase db(folder.getChildFile("library.db"));
        const auto root = db.addConnectedRoot(rootFolder);
        expect(root > 0);

        const auto keepFile = keepFolder.getChildFile("sentinel.wav");
        expect(db.publishScan(root, { makeFolder(keepFolder, 1) }, { makeFile(keepFile, root) }, 1, 1, 10));

        sampledicer::SampleScanner scanner(db);
        scanner.startScan(root);
        scanner.cancelScan();

        expect(waitUntil([&] { return ! scanner.isScanning(); }, 5000));
        expectEquals(static_cast<int>(db.getFilesInFolder(keepFolder.getFullPathName()).size()), 1);
    }
};

static DatabaseScanTests databaseScanTests;
