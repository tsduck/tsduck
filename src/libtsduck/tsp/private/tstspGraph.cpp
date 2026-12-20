//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tstspGraph.h"
#include "tstspGraphBuilder.h"
#include "tstspInputExecutor.h"
#include "tstspOutputExecutor.h"
#include "tstspProcessorExecutor.h"
#include "tstspCore.h"


//----------------------------------------------------------------------------
// Constructor and destructor.
//----------------------------------------------------------------------------

ts::tsp::Graph::Graph(const std::shared_ptr<Core>& core, TSProcessorArgs& args, const PluginEventHandlerRegistry& handlers) :
    _core(core),
    _args(args),
    _handlers(handlers)
{
}

ts::tsp::Graph::~Graph()
{
    abort();
    waitForTermination();
    cleanup();
}


//----------------------------------------------------------------------------
// Deallocate everything.
//----------------------------------------------------------------------------

void ts::tsp::Graph::cleanup()
{
    // Delete branches first: they unlink the stages from their rings.
    for (auto br : _branches) {
        delete br;
    }
    _branches.clear();

    // Delete all plugin executors.
    for (auto pl : _plugins) {
        delete pl;
    }
    _plugins.clear();

    // Delete dispatch points and their ports.
    for (auto dp : _dispatches) {
        delete dp;
    }
    _dispatches.clear();
    _topo_order.clear();
    _started = false;
}


//----------------------------------------------------------------------------
// Find a dispatch point by name.
//----------------------------------------------------------------------------

ts::tsp::DispatchPoint* ts::tsp::Graph::findDispatch(const UString& name) const
{
    for (auto dp : _dispatches) {
        if (dp->name() == name) {
            return dp;
        }
    }
    return nullptr;
}


//----------------------------------------------------------------------------
// Get the branch which feeds the first input of a dispatch point.
//----------------------------------------------------------------------------

ts::tsp::Branch* ts::tsp::Graph::firstInputBranch(DispatchPoint* dp) const
{
    const size_t first = dp->firstInput();
    return first < dp->inputs().size() ? dp->inputs()[first]->branch() : nullptr;
}


//----------------------------------------------------------------------------
// Build the graph.
//----------------------------------------------------------------------------

bool ts::tsp::Graph::build()
{
    Report& report(_core->report());

    // Validate and optimize the model of the graph.
    GraphBuilder builder(_args, report);
    if (!builder.build()) {
        return false;
    }
    _topo_order = builder.topologicalOrder();

    // Create the dispatch points.
    for (const auto& it : builder.dispatches()) {
        _dispatches.push_back(new DispatchPoint(it.first, it.second, report));
    }

    // Create all branches, plugin executors and ports.
    const size_t plugin_count = builder.pluginCount();
    _plugins.resize(plugin_count, nullptr);
    const auto& models(builder.branches());
    bool realtime = _args.realtime.has_value() && *_args.realtime;

    for (size_t bi = 0; bi < models.size(); ++bi) {
        const auto& model(models[bi]);
        Branch* branch = new Branch(bi);
        _branches.push_back(branch);

        // Head of branch is a dispatch output port.
        if (model.begin.isDispatch()) {
            DispatchPoint* dp = findDispatch(model.begin.dispatch);
            assert(dp != nullptr);
            branch->addStage(dp->addOutput(model.begin.output_args));
        }

        // All plugins in the branch.
        for (size_t pi = 0; pi < model.plugins.size(); ++pi) {
            const auto& pm(model.plugins[pi]);
            PluginExecutor* exec = nullptr;
            switch (pm.type) {
                case PluginType::INPUT:
                    // The input thread has the highest priority to be always ready to load incoming packets.
                    exec = new InputExecutor(_core, _args, _handlers, pm.options, ThreadAttributes().setPriority(ThreadAttributes::GetMaximumPriority()));
                    break;
                case PluginType::OUTPUT:
                    exec = new OutputExecutor(_core, _args, _handlers, pm.options, ThreadAttributes().setPriority(ThreadAttributes::GetHighPriority()));
                    break;
                case PluginType::PROCESSOR:
                default:
                    exec = new ProcessorExecutor(_core, _args, _handlers, pm.options, ThreadAttributes());
                    break;
            }
            assert(pm.index < plugin_count);
            _plugins[pm.index] = exec;
            branch->addStage(exec);
            exec->setPosition(pm.index, plugin_count, bi, models.size(), pi);
            realtime = realtime || exec->isRealTime();
        }

        // Tail of branch is a dispatch input port.
        if (model.end.isDispatch()) {
            DispatchPoint* dp = findDispatch(model.end.dispatch);
            assert(dp != nullptr);
            branch->addStage(dp->addInput(model.end.input_args));
        }

        // A branch needs at least a head and a tail.
        if (branch->stages().size() < 2) {
            report.error(u"branch %d has no plugin", bi);
        }
    }

    // Check if realtime defaults are explicitly disabled. In that case, ignore real-time preferences for plugins.
    if (_args.realtime.has_value() && !*_args.realtime) {
        realtime = false;
    }

    // Now, we definitely know if we are in offline or realtime mode. Adjust some default parameters.
    _args.applyDefaults(realtime);

    // Exit on error when initializing the plugins.
    if (report.gotErrors()) {
        report.debug(u"error when initializing the plugins");
        return false;
    }

    // Decode command line parameters for all plugins.
    for (auto exec : _plugins) {
        exec->setRealTimeForAll(realtime);
        if (!exec->plugin()->getOptions()) {
            report.debug(u"getOptions() error in plugin %s", exec->pluginName());
            return false;
        }
    }

    // Prepare dispatch points.
    for (auto dp : _dispatches) {
        if (!dp->prepare(report)) {
            return false;
        }
    }

    // Allocate buffers for all branches.
    for (auto br : _branches) {
        if (!br->allocateBuffers(_args.ts_buffer_size / PKT_SIZE, report)) {
            return false;
        }
    }
    return true;
}


//----------------------------------------------------------------------------
// Start the graph.
//----------------------------------------------------------------------------

bool ts::tsp::Graph::start()
{
    Report& report(_core->report());

    // Start all plugins, except outputs, in reverse topological order (input plugins last).
    for (auto bit = _topo_order.rbegin(); bit != _topo_order.rend(); ++bit) {
        const auto& stages(_branches[*bit]->stages());
        for (auto sit = stages.rbegin(); sit != stages.rend(); ++sit) {
            PluginExecutor* exec = dynamic_cast<PluginExecutor*>(*sit);
            if (exec != nullptr && exec->plugin()->type() != PluginType::OUTPUT && !exec->plugin()->start()) {
                report.debug(u"start() error in plugin %s", exec->pluginName());
                return false;
            }
        }
    }

    // Initialize the buffers of all branches, in topological order, to propagate the initial bitrate.
    std::vector<BitRate> bitrates(_branches.size(), 0);
    std::vector<BitRateConfidence> confidences(_branches.size(), BitRateConfidence::LOW);
    for (size_t bi : _topo_order) {
        Branch* branch = _branches[bi];
        InputExecutor* input = dynamic_cast<InputExecutor*>(branch->head());
        if (input != nullptr) {
            // Preload the buffer from the input plugin.
            branch->initEmpty(0, BitRateConfidence::LOW);
            size_t count = 0;
            if (!input->preload(count, bitrates[bi], confidences[bi])) {
                report.debug(u"init buffer error in plugin %s", input->pluginName());
                return false;
            }
            branch->initPreloaded(count, bitrates[bi], confidences[bi]);
        }
        else {
            // Branch from a dispatch point, get bitrate from first input of the dispatch point.
            DispatchOutputPort* port = dynamic_cast<DispatchOutputPort*>(branch->head());
            assert(port != nullptr);
            Branch* up = firstInputBranch(port->dispatch());
            if (up != nullptr) {
                bitrates[bi] = bitrates[up->index()];
                confidences[bi] = confidences[up->index()];
            }
            branch->initEmpty(bitrates[bi], confidences[bi]);
        }
    }

    // Start the output plugins (we now have an idea of the bitrate).
    for (auto exec : _plugins) {
        if (exec->plugin()->type() == PluginType::OUTPUT && !exec->plugin()->start()) {
            report.debug(u"start() error in output plugin %s", exec->pluginName());
            return false;
        }
    }

    // Start all plugin executors threads, then all dispatch threads.
    for (auto exec : _plugins) {
        exec->start();
    }
    for (auto dp : _dispatches) {
        dp->start();
    }
    _started = true;
    return true;
}


//----------------------------------------------------------------------------
// Abort all plugins and dispatch points.
//----------------------------------------------------------------------------

void ts::tsp::Graph::abort()
{
    for (auto exec : _plugins) {
        if (exec != nullptr) {
            exec->setAbort();
        }
    }
    for (auto dp : _dispatches) {
        dp->abort();
    }
}


//----------------------------------------------------------------------------
// Wait for the termination of all threads.
//----------------------------------------------------------------------------

void ts::tsp::Graph::waitForTermination()
{
    for (auto exec : _plugins) {
        if (exec != nullptr) {
            exec->waitForTermination();
        }
    }
    for (auto dp : _dispatches) {
        dp->waitForTermination();
    }
}
