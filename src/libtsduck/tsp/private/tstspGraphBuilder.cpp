//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tstspGraphBuilder.h"


//----------------------------------------------------------------------------
// Constructor.
//----------------------------------------------------------------------------

ts::tsp::GraphBuilder::GraphBuilder(const TSProcessorArgs& args, Report& report) :
    _args(args),
    _report(report)
{
}


//----------------------------------------------------------------------------
// Build and validate the model of the graph.
//----------------------------------------------------------------------------

bool ts::tsp::GraphBuilder::build()
{
    _branches.clear();
    _topo_order.clear();
    _dispatches = _args.dispatches;
    _plugin_count = 0;

    if (_args.branches.empty()) {
        _report.error(u"no plugin in transport stream processor");
        return false;
    }

    // Build the model of branches, numbering plugins in command line order.
    bool success = true;
    for (const auto& br : _args.branches) {
        BranchModel model;
        model.begin = br.begin;
        model.end = br.end;
        if (!br.begin.isDispatch()) {
            model.plugins.push_back({PluginType::INPUT, br.begin.plugin, _plugin_count++});
        }
        for (const auto& pl : br.plugins) {
            model.plugins.push_back({PluginType::PROCESSOR, pl, _plugin_count++});
        }
        if (!br.end.isDispatch()) {
            model.plugins.push_back({PluginType::OUTPUT, br.end.plugin, _plugin_count++});
        }
        if (br.begin.isDispatch() && br.end.isDispatch() && br.begin.dispatch == br.end.dispatch) {
            _report.error(u"loop on dispatch point \"%s\"", br.begin.dispatch);
            success = false;
        }
        _branches.push_back(model);
    }

    // Make sure that all dispatch points are described.
    for (const auto& br : _branches) {
        if (br.begin.isDispatch()) {
            _dispatches[br.begin.dispatch];
        }
        if (br.end.isDispatch()) {
            _dispatches[br.end.dispatch];
        }
    }

    // Each dispatch point must have at least one input and one output.
    std::map<UString, std::vector<size_t>> inputs, outputs;
    collectPorts(inputs, outputs);
    for (const auto& it : _dispatches) {
        if (inputs[it.first].empty()) {
            _report.error(u"dispatch point \"%s\" has no input (-E)", it.first);
            success = false;
        }
        if (outputs[it.first].empty()) {
            _report.error(u"dispatch point \"%s\" has no output (-B)", it.first);
            success = false;
        }
    }

    // Check the structure of the graph.
    success = success && checkLoops() && checkPartitioning();

    // Optimize the graph.
    if (success) {
        optimize();
        success = checkLoops(); // recompute topological order
    }
    return success;
}


//----------------------------------------------------------------------------
// Lists of branches ending in and beginning at each dispatch point.
//----------------------------------------------------------------------------

void ts::tsp::GraphBuilder::collectPorts(std::map<UString, std::vector<size_t>>& inputs, std::map<UString, std::vector<size_t>>& outputs) const
{
    inputs.clear();
    outputs.clear();
    for (size_t i = 0; i < _branches.size(); ++i) {
        if (_branches[i].end.isDispatch()) {
            inputs[_branches[i].end.dispatch].push_back(i);
        }
        if (_branches[i].begin.isDispatch()) {
            outputs[_branches[i].begin.dispatch].push_back(i);
        }
    }
}


//----------------------------------------------------------------------------
// Check the absence of loop and compute the topological order.
//----------------------------------------------------------------------------

bool ts::tsp::GraphBuilder::checkLoops()
{
    // Kahn's algorithm on the graph of branches. Branch A feeds branch B when A ends in the dispatch point where B begins.
    std::map<UString, std::vector<size_t>> inputs, outputs;
    collectPorts(inputs, outputs);

    // Number of upstream branches of each branch.
    std::vector<size_t> in_degree(_branches.size(), 0);
    for (size_t i = 0; i < _branches.size(); ++i) {
        if (_branches[i].begin.isDispatch()) {
            in_degree[i] = inputs[_branches[i].begin.dispatch].size();
        }
    }

    std::list<size_t> ready;
    for (size_t i = 0; i < _branches.size(); ++i) {
        if (in_degree[i] == 0) {
            ready.push_back(i);
        }
    }

    _topo_order.clear();
    while (!ready.empty()) {
        const size_t i = ready.front();
        ready.pop_front();
        _topo_order.push_back(i);
        if (_branches[i].end.isDispatch()) {
            for (size_t next : outputs[_branches[i].end.dispatch]) {
                assert(in_degree[next] > 0);
                if (--in_degree[next] == 0) {
                    ready.push_back(next);
                }
            }
        }
    }

    if (_topo_order.size() < _branches.size()) {
        // Some branches are in a loop.
        UStringVector names;
        for (size_t i = 0; i < _branches.size(); ++i) {
            if (in_degree[i] > 0 && _branches[i].begin.isDispatch()) {
                names.push_back(_branches[i].begin.dispatch);
            }
        }
        std::sort(names.begin(), names.end());
        names.erase(std::unique(names.begin(), names.end()), names.end());
        _report.error(u"loop in the graph of plugins, through dispatch points: %s", UString::Join(names));
        return false;
    }
    return true;
}


//----------------------------------------------------------------------------
// Check the absence of partitioning.
//----------------------------------------------------------------------------

bool ts::tsp::GraphBuilder::checkPartitioning()
{
    std::map<UString, std::vector<size_t>> inputs, outputs;
    collectPorts(inputs, outputs);

    // Undirected walk from the first branch.
    std::vector<bool> visited(_branches.size(), false);
    std::list<size_t> todo {0};
    visited[0] = true;
    size_t count = 1;
    while (!todo.empty()) {
        const size_t i = todo.front();
        todo.pop_front();
        std::vector<size_t> neighbours;
        for (const auto* end : {&_branches[i].begin, &_branches[i].end}) {
            if (end->isDispatch()) {
                neighbours.insert(neighbours.end(), inputs[end->dispatch].begin(), inputs[end->dispatch].end());
                neighbours.insert(neighbours.end(), outputs[end->dispatch].begin(), outputs[end->dispatch].end());
            }
        }
        for (size_t n : neighbours) {
            if (!visited[n]) {
                visited[n] = true;
                count++;
                todo.push_back(n);
            }
        }
    }

    if (count < _branches.size()) {
        _report.error(u"the graph of plugins is partitioned in several disconnected parts");
        return false;
    }
    return true;
}


//----------------------------------------------------------------------------
// Remove dispatch points with one input and one output when possible.
//----------------------------------------------------------------------------

void ts::tsp::GraphBuilder::optimize()
{
    bool merged = false;
    do {
        merged = false;
        std::map<UString, std::vector<size_t>> inputs, outputs;
        collectPorts(inputs, outputs);
        for (auto it = _dispatches.begin(); it != _dispatches.end(); ++it) {
            const auto& in(inputs[it->first]);
            const auto& out(outputs[it->first]);
            if (in.size() == 1 && out.size() == 1 && in[0] != out[0] && !it->second.requiresDispatchPoint() &&
                _branches[out[0]].begin.output_args.mode == DispatchOutputMode::SYNC)
            {
                // Merge the downstream branch into the upstream one.
                _report.debug(u"optimizing away dispatch point \"%s\"", it->first);
                BranchModel& up(_branches[in[0]]);
                const BranchModel& down(_branches[out[0]]);
                up.plugins.insert(up.plugins.end(), down.plugins.begin(), down.plugins.end());
                up.end = down.end;
                _branches.erase(_branches.begin() + out[0]);
                _dispatches.erase(it);
                merged = true;
                break;
            }
        }
    } while (merged);
}
