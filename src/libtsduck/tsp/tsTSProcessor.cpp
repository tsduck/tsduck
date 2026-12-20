//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tsTSProcessor.h"
#include "tstspGraph.h"
#include "tstspControlServer.h"
#include "tstspCore.h"


//----------------------------------------------------------------------------
// Constructor and destructor.
//----------------------------------------------------------------------------

ts::TSProcessor::TSProcessor(Report& report) :
    _report(report),
    _core(std::make_shared<tsp::Core>(_tsp_options, report))
{
}

ts::TSProcessor::~TSProcessor()
{
    // Wait for processing termination to avoid other threads accessing a destroyed object.
    waitForTermination();
}


//----------------------------------------------------------------------------
// Deallocate and cleanup internal resources.
//----------------------------------------------------------------------------

void ts::TSProcessor::cleanupInternal()
{
    // Terminate and delete the control server.
    // This must be done first since the control server accesses the plugin executors.
    if (_control != nullptr) {
        // Deleting the object terminates the server thread.
        delete _control;
        _control = nullptr;
    }

    // Deleting the graph aborts and waits for all threads.
    if (_graph != nullptr) {
        delete _graph;
        _graph = nullptr;
    }
}


//----------------------------------------------------------------------------
// Start the TS processing.
//----------------------------------------------------------------------------

bool ts::TSProcessor::start(const TSProcessorArgs& args)
{
    std::lock_guard<std::recursive_mutex> lock(_mutex);

    // Check if we are already started.
    if (_graph != nullptr || _terminating) {
        _report.error(u"TS processing already started");
        return false;
    }

    // Keep command line options for further use.
    _tsp_options = args;
    _core->reset();

    // Check or adjust a few parameters.
    _tsp_options.ts_buffer_size = std::max(_tsp_options.ts_buffer_size, TSProcessorArgs::MIN_BUFFER_SIZE);

    // Clear errors on the report, used to check further initialisation errors.
    _report.resetErrors();

    // Build the graph: load all plugins and analyze their command line arguments, allocate buffers.
    _graph = new tsp::Graph(_core, _tsp_options, *this);
    if (!_graph->build() || !_graph->start()) {
        cleanupInternal();
        return false;
    }

    // Create a control server thread. Display but ignore errors (not a fatal error).
    _control = new tsp::ControlServer(_core, _tsp_options, _graph);
    _control->open();

    return true;
}


//----------------------------------------------------------------------------
// Check if the TS processing is started.
//----------------------------------------------------------------------------

bool ts::TSProcessor::isStarted()
{
    // Same as v3: the processing remains started while waitForTermination() is waiting.
    std::lock_guard<std::recursive_mutex> lock(_mutex);
    return _graph != nullptr;
}


//----------------------------------------------------------------------------
// Abort the processing.
//----------------------------------------------------------------------------

void ts::TSProcessor::abort()
{
    _report.debug(u"aborting all plugins...");
    std::lock_guard<std::recursive_mutex> lock(_mutex);
    if (_graph != nullptr) {
        _graph->abort();
    }
}


//----------------------------------------------------------------------------
// Suspend the calling thread until TS processing is completed.
//----------------------------------------------------------------------------

void ts::TSProcessor::waitForTermination()
{
    tsp::Graph* graph = nullptr;
    {
        std::lock_guard<std::recursive_mutex> lock(_mutex);
        if (_graph == nullptr || _terminating) {
            return;
        }
        _terminating = true;
        graph = _graph;
    }

    // Wait for threads to terminate, without holding the mutex (abort() must remain possible).
    graph->waitForTermination();

    std::lock_guard<std::recursive_mutex> lock(_mutex);

    // Make sure the control server thread is terminated before deleting plugins.
    if (_control != nullptr) {
        _control->close();
    }

    // Deallocate all plugins and plugin executor
    cleanupInternal();
    _terminating = false;
}


//----------------------------------------------------------------------------
// Input switching on dispatch points.
//----------------------------------------------------------------------------

bool ts::TSProcessor::switchInput(const UString& dispatch, size_t index)
{
    std::lock_guard<std::recursive_mutex> lock(_mutex);
    tsp::DispatchPoint* dp = _graph == nullptr ? nullptr : _graph->findDispatch(dispatch);
    return dp != nullptr && dp->switchInput(index);
}

bool ts::TSProcessor::nextInput(const UString& dispatch)
{
    std::lock_guard<std::recursive_mutex> lock(_mutex);
    tsp::DispatchPoint* dp = _graph == nullptr ? nullptr : _graph->findDispatch(dispatch);
    if (dp != nullptr) {
        dp->nextInput();
    }
    return dp != nullptr;
}

bool ts::TSProcessor::previousInput(const UString& dispatch)
{
    std::lock_guard<std::recursive_mutex> lock(_mutex);
    tsp::DispatchPoint* dp = _graph == nullptr ? nullptr : _graph->findDispatch(dispatch);
    if (dp != nullptr) {
        dp->previousInput();
    }
    return dp != nullptr;
}

size_t ts::TSProcessor::currentInput(const UString& dispatch)
{
    std::lock_guard<std::recursive_mutex> lock(_mutex);
    tsp::DispatchPoint* dp = _graph == nullptr ? nullptr : _graph->findDispatch(dispatch);
    return dp == nullptr ? NPOS : dp->currentInput();
}
