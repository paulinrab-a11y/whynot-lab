#include "SaveQueue.h"

#include <map>
#include <vector>

namespace whynot
{

SaveQueue::SaveQueue (ProjectModel& m)
    : juce::Thread ("WHYNOT salvar"), model (m)
{
    model.addListener (this);
    drained.signal();
    startThread (juce::Thread::Priority::normal);
}

SaveQueue::~SaveQueue()
{
    model.removeListener (this);

    // o projeto que a pessoa mandou salvar vai para o disco antes do app fechar, por mais que demore
    while (busy())
        drained.wait (50);

    signalThreadShouldExit();
    wake.signal();
    stopThread (-1);
    cancelPendingUpdate();
}

void SaveQueue::add (Work work, Done done)
{
    ++addCount;

    {
        const juce::ScopedLock sl (lock);
        pending.push_back ({ std::move (work), std::move (done) });
        drained.reset();
    }

    wake.signal();
}

bool SaveQueue::busy() const
{
    const juce::ScopedLock sl (lock);
    return writing || ! pending.empty();
}

bool SaveQueue::waitUntilIdle (int timeoutMs)
{
    JUCE_ASSERT_MESSAGE_THREAD

    const auto deadline = juce::Time::getMillisecondCounterHiRes() + timeoutMs;

    while (busy())
    {
        if (timeoutMs >= 0 && juce::Time::getMillisecondCounterHiRes() >= deadline)
            return false;

        drained.wait (20);
    }

    handleUpdateNowIfNeeded();
    return true;
}

void SaveQueue::run()
{
    while (! threadShouldExit())
    {
        Job job;

        {
            const juce::ScopedLock sl (lock);

            if (pending.empty())
            {
                writing = false;
                drained.signal();
            }
            else
            {
                job = std::move (pending.front());
                pending.pop_front();
                writing = true;
            }
        }

        if (! job.work)
        {
            wake.wait (500);
            continue;
        }

        try
        {
            job.result = job.work();
        }
        catch (const std::exception& e)
        {
            job.result = juce::Result::fail (juce::String ("Erro ao salvar: ") + e.what());
        }

        {
            const juce::ScopedLock sl (lock);
            finished.push_back (std::move (job));
        }

        triggerAsyncUpdate();
    }
}

void SaveQueue::handleAsyncUpdate()
{
    std::deque<Job> ready;

    {
        const juce::ScopedLock sl (lock);
        ready.swap (finished);
    }

    for (auto& job : ready)
    {
        ++deliveredCount;

        if (job.done)
            job.done (job.result);
    }
}

//==============================================================================
namespace
{
    /** Todo campo de caminho do projeto, sempre na mesma ordem: o salvar não muda a ordem de nada. */
    std::vector<juce::String*> pathFields (Project& p)
    {
        std::vector<juce::String*> out;

        for (auto& c : p.channels)
        {
            out.push_back (&c.samplePath);

            for (auto& l : c.layers)
                out.push_back (&l.samplePath);
        }

        p.forEachPlaylistItem ([&out] (PlaylistItem& i) { out.push_back (&i.file); });
        return out;
    }
}

int applySavedPaths (Project before, Project after, Project& into)
{
    const auto from = pathFields (before), to = pathFields (after);
    std::map<juce::String, juce::String> moved;

    for (size_t i = 0; i < from.size() && i < to.size(); ++i)
        if (*from[i] != *to[i])
            moved[*from[i]] = *to[i];

    int changed = 0;

    for (auto* path : pathFields (into))
    {
        if (const auto it = moved.find (*path); it != moved.end())
        {
            *path = it->second;
            ++changed;
        }
    }

    // de onde o sample veio (o "originalPath" que o salvar preencheu), pelo id do canal
    for (auto& c : into.channels)
        if (c.originalPath.isEmpty())
            for (auto& a : after.channels)
                if (a.id == c.id && a.originalPath.isNotEmpty() && a.samplePath == c.samplePath)
                    c.originalPath = a.originalPath;

    return changed;
}

} // namespace whynot
