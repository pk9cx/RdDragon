// Desktop selection and validation run off the render thread. Only this worker
// writes the result. The render thread consumes it after joining the worker.
struct Picker {
    pthread_t worker{};
    bool busy = false, showingExtraction = false;
    std::atomic<ImportPhase> phase{ImportPhase::Idle};
    string error, id;

    void cancel() {
        auto expected = ImportPhase::Choosing;
        phase.compare_exchange_strong(expected, ImportPhase::Canceling);
    }
    static void *run(void *data) {
        auto &job = *static_cast<Picker *>(data);
        string path;
        job.error = choosePack(path, job.phase);
        auto expected = ImportPhase::Choosing;
        if (job.error.empty() && !path.empty() &&
            job.phase.compare_exchange_strong(expected, ImportPhase::Extracting))
            job.error = importPack(path, job.id);
        job.phase.store(ImportPhase::Done);
        return nullptr;
    }
    bool start() {
        if (busy)
            return false;
        error.clear();
        id.clear();
        showingExtraction = false;
        phase.store(ImportPhase::Choosing);
        busy = pthread_create(&worker, nullptr, run, this) == 0;
        if (!busy)
            phase.store(ImportPhase::Idle);
        return busy;
    }
    void finish() {
        pthread_join(worker, nullptr);
        busy = false;
        phase.store(ImportPhase::Idle);
    }
};
Picker picker;
