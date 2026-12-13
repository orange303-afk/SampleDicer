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
        testCancelAfterStagedFiles();
        testFolderPathWildcardsAreLiteral();
        testOverlappingRootsKeepOwnership();
        testScannerSurvivesCancel();
        testScannerSingletonUsesSharedDatabase();
        testNestedSubfolderQueriesWorkOnHostPaths();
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


    void testCancelAfterStagedFiles()
    {
        beginTest("Cancelling after more than a thousand staged files keeps the old index");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();

        const auto rootFolder = folder.getChildFile("root");
        rootFolder.createDirectory();
        for (int dir = 0; dir < 200; ++dir)
            writeEmptyFiles(rootFolder.getChildFile("dir" + juce::String(dir)), "s", 20);

        const auto keepFolder = folder.getChildFile("keep");
        keepFolder.createDirectory();

        sampledicer::SampleDatabase db(folder.getChildFile("library.db"));
        const auto root = db.addConnectedRoot(rootFolder);
        expect(root > 0);
        const auto keepFile = keepFolder.getChildFile("sentinel.wav");
        expect(db.publishScan(root, { makeFolder(keepFolder, 1) }, { makeFile(keepFile, root) }, 1, 1, 10));

        sampledicer::SampleScanner scanner(db);
        scanner.startScan(root);
        expect(waitUntil([&] { return scanner.getFilesFound() > 1000; }, 10000));
        scanner.cancelScan();
        expect(waitUntil([&] { return ! scanner.isScanning(); }, 10000));

        expectEquals(static_cast<int>(db.getFilesInFolder(keepFolder.getFullPathName()).size()), 1);
    }

    void testFolderPathWildcardsAreLiteral()
    {
        beginTest("Folder paths with underscores are matched literally");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();

        const auto rootFolder = folder.getChildFile("root");
        rootFolder.createDirectory();

        sampledicer::SampleDatabase db(folder.getChildFile("library.db"));
        const auto root = db.addConnectedRoot(rootFolder);
        expect(root > 0);

        const auto literalFolder = rootFolder.getChildFile("Kick_01");
        const auto siblingFolder = rootFolder.getChildFile("KickA01");
        const auto literalFile = literalFolder.getChildFile("one.wav");
        const auto siblingFile = siblingFolder.getChildFile("two.wav");

        expect(db.publishScan(root,
                              { makeFolder(literalFolder, 1), makeFolder(siblingFolder, 1) },
                              { makeFile(literalFile, root), makeFile(siblingFile, root) },
                              2, 2, 10));

        const auto recursive = db.getAllFilesInFolderRecursive(literalFolder);
        expectEquals(recursive.size(), 1);
        if (recursive.size() == 1)
            expect(recursive[0] == literalFile);
    }

    void testOverlappingRootsKeepOwnership()
    {
        beginTest("A nested scan does not steal rows owned by its parent root");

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

        const auto sharedRows = db.getFilesInFolder(sharedFolder.getFullPathName());
        expectEquals(static_cast<int>(sharedRows.size()), 1);
        if (sharedRows.size() == 1)
            expectEquals(sharedRows[0].rootId, parentRoot);

        sampledicer::RootFolderRecord parentRecord;
        expect(db.getRootById(parentRoot, parentRecord));
        expectEquals(parentRecord.totalFiles, 2);
    }

    void testScannerSurvivesCancel()
    {
        beginTest("A scanner can run again after a cancellation");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();

        const auto rootFolder = folder.getChildFile("root");
        writeEmptyFiles(rootFolder, "file", 30);

        sampledicer::SampleDatabase db(folder.getChildFile("library.db"));
        const auto root = db.addConnectedRoot(rootFolder);
        expect(root > 0);

        sampledicer::SampleScanner scanner(db);
        scanner.startScan(root);
        scanner.cancelScan();
        expect(waitUntil([&] { return ! scanner.isScanning(); }, 5000));

        scanner.startScan(root);
        expect(waitUntil([&] { return ! scanner.isScanning() && scanner.getFilesFound() >= 30; }, 10000));
    }

    void testScannerSingletonUsesSharedDatabase()
    {
        beginTest("The scanner singleton uses the shared sample database");

        expect(&sampledicer::SampleScanner::getInstance().getDatabase()
               == &sampledicer::SampleDatabase::getInstance());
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

    void testNestedSubfolderQueriesWorkOnHostPaths()
    {
        beginTest("Recursive queries and root ownership checks work with nested folders on all OS path separators");

        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        folder.createDirectory();

        const auto rootFolder = folder.getChildFile("root");
        const auto subFolder = rootFolder.getChildFile("drums");
        const auto deepFolder = subFolder.getChildFile("kicks");
        deepFolder.createDirectory();

        sampledicer::SampleDatabase db(folder.getChildFile("library.db"));
        const auto rootId = db.addConnectedRoot(rootFolder);
        expect(rootId > 0);

        const auto fileA = rootFolder.getChildFile("top.wav");
        const auto fileB = subFolder.getChildFile("snare.wav");
        const auto fileC = deepFolder.getChildFile("kick.wav");

        expect(db.publishScan(rootId,
                              { makeFolder(rootFolder, 1), makeFolder(subFolder, 1), makeFolder(deepFolder, 1) },
                              { makeFile(fileA, rootId), makeFile(fileB, rootId), makeFile(fileC, rootId) },
                              3, 3, 100));

        expect(db.isFolderInsideConnectedRoot(deepFolder));
        expectEquals(db.findRootIdForFolder(deepFolder), rootId);
        expectEquals(db.getAllFilesInFolderRecursive(rootFolder).size(), 3);
        expectEquals(static_cast<int>(db.getAllFilesInFolderRecursiveRecords(subFolder.getFullPathName()).size()), 2);
    }
};

static DatabaseScanTests databaseScanTests;
