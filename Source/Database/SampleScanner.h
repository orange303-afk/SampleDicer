#pragma once

#include <JuceHeader.h>
#include "SampleDatabase.h"
#include <atomic>
#include <queue>
#include <set>

namespace sampledicer
{

class SampleScanner : public juce::Thread
{
public:
    class Listener
    {
    public:
        virtual ~Listener() = default;
        virtual void scanStarted(int /*rootId*/, const juce::String& /*rootName*/) {}
        virtual void scanProgress(int /*rootId*/, int /*count*/, float /*progress*/, const juce::String& /*currentDir*/) {}
        virtual void scanFinished(int /*rootId*/, int /*totalFiles*/, int /*totalFolders*/, bool /*cancelled*/) {}
        virtual void scanFailed(int /*rootId*/, const juce::String& /*error*/) {}
        virtual void allScansFinished() {}
    };

    static SampleScanner& getInstance();

    SampleScanner();
    explicit SampleScanner(SampleDatabase& databaseToUse);
    ~SampleScanner() override;

    void addListener(Listener* l);
    void removeListener(Listener* l);

    void startScan(int rootId = -1);
    void cancelScan();

    bool isScanning() const { return scanning.load(); }
    SampleDatabase& getDatabase() const noexcept { return database; }
    int getFilesFound() const { return filesFound.load(); }
    juce::String getCurrentFolder() const;
    float getProgress() const { return currentProgress.load(); }

    void run() override;

private:
    void notifyScanStarted(int rootId, const juce::String& name);
    void notifyScanProgress(int rootId, int files, float prog, const juce::String& dir);
    void notifyScanFinished(int rootId, int totalFiles, int totalFolders, bool cancelled);
    void notifyScanFailed(int rootId, const juce::String& error);
    void notifyAllScansFinished();

    juce::ListenerList<Listener> listeners;
    std::atomic<bool> scanning { false };
    std::atomic<int> filesFound { 0 };
    std::atomic<float> currentProgress { 0.0f };

    mutable juce::CriticalSection pathLock;
    juce::String currentDirName;

    SampleDatabase& database;
    juce::CriticalSection queueLock;
    juce::WaitableEvent wakeEvent;
    std::atomic<bool> cancelRequested { false };
    std::queue<int> rootQueue;
    std::set<int> queuedRoots;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SampleScanner)
};

} // namespace sampledicer
