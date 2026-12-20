//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------
//
//  TSUnit test suite for the graph of plugins in class ts::TSProcessor
//  (branches and dispatch points).
//
//----------------------------------------------------------------------------

#include "tsTSProcessor.h"
#include "tsArgsWithPlugins.h"
#include "tsPluginEventHandlerInterface.h"
#include "tsPluginEventData.h"
#include "tsDuckContext.h"
#include "tsAsyncReport.h"
#include "tsunit.h"


//----------------------------------------------------------------------------
// The test fixture
//----------------------------------------------------------------------------

class TSProcessorGraphTest: public tsunit::Test
{
    TSUNIT_DECLARE_TEST(NoDispatchPoint);
    TSUNIT_DECLARE_TEST(CommandLine);
    TSUNIT_DECLARE_TEST(CommandLineErrors);
    TSUNIT_DECLARE_TEST(TwoInputsTwoOutputs);
    TSUNIT_DECLARE_TEST(TwoInputsTwoOutputsMix);
    TSUNIT_DECLARE_TEST(OptimizedDispatchPoint);
};

TSUNIT_REGISTER(TSProcessorGraphTest);


//----------------------------------------------------------------------------
// An event handler for memory output plugins: fill a vector of packets.
//----------------------------------------------------------------------------

namespace {
    class Output: public ts::PluginEventHandlerInterface
    {
        TS_NOCOPY(Output);
    public:
        Output() = default;
        ts::TSPacketVector packets {};
        size_t plugin_index = ts::NPOS;
        virtual void handlePluginEvent(const ts::PluginEventContext& context) override;
    };

    void Output::handlePluginEvent(const ts::PluginEventContext& context)
    {
        plugin_index = context.pluginIndex();
        ts::PluginEventData* data = dynamic_cast<ts::PluginEventData*>(context.pluginData());
        if (data != nullptr) {
            const size_t count = data->size() / ts::PKT_SIZE;
            const size_t index = packets.size();
            packets.resize(index + count);
            ts::TSPacket::Copy(&packets[index], data->data(), count);
        }
    }

    // Register an output handler for a given global plugin index.
    void RegisterOutput(ts::TSProcessor& tsp, Output& output, size_t plugin_index)
    {
        ts::PluginEventHandlerRegistry::Criteria crit;
        crit.plugin_index = plugin_index;
        crit.plugin_type = ts::PluginType::OUTPUT;
        tsp.registerEventHandler(&output, crit);
    }

    // Count packets with a given PID.
    size_t CountPID(const ts::TSPacketVector& packets, ts::PID pid)
    {
        return std::count_if(packets.begin(), packets.end(), [pid](const ts::TSPacket& p) { return p.getPID() == pid; });
    }

    // Check that the continuity counters of a PID are contiguous.
    bool ContiguousCC(const ts::TSPacketVector& packets, ts::PID pid)
    {
        bool first = true;
        uint8_t cc = 0;
        for (const auto& p : packets) {
            if (p.getPID() == pid) {
                if (!first && p.getCC() != ((cc + 1) & 0x0F)) {
                    return false;
                }
                first = false;
                cc = p.getCC();
            }
        }
        return true;
    }

    // Plugin options shortcuts.
    ts::PluginOptions Craft(ts::PID pid, size_t count)
    {
        return ts::PluginOptions(u"craft", {u"--pid", ts::UString::Decimal(pid, 0, true, u""), u"--count", ts::UString::Decimal(count, 0, true, u"")});
    }

    const ts::PluginOptions Memory(u"memory");

    // Build options for the analysis of command lines.
    class Options: public ts::ArgsWithPlugins
    {
        TS_NOBUILD_NOCOPY(Options);
    public:
        Options(const ts::UStringVector& args);
        bool valid = false;
        ts::DuckContext duck {this};
        ts::TSProcessorArgs tsp_args {};
    };

    Options::Options(const ts::UStringVector& args) :
        ts::ArgsWithPlugins(0, UNLIMITED_COUNT, 0, UNLIMITED_COUNT, 0, UNLIMITED_COUNT, u"test", u"", NO_EXIT_ON_ERROR | NO_ERROR_DISPLAY)
    {
        allowDispatchPoints(true);
        tsp_args.defineArgs(*this);
        valid = analyze(u"test", args, false) && tsp_args.loadArgs(duck, *this);
    }

    // A thread-safe report, quiet unless debug is enabled in tsunit.
    int LogLevel()
    {
        return tsunit::Debug::On() ? ts::Severity::Debug : ts::Severity::Warning;
    }
}


//----------------------------------------------------------------------------
// No dispatch point: same as v3, one linear chain.
//----------------------------------------------------------------------------

TSUNIT_DEFINE_TEST(NoDispatchPoint)
{
    ts::TSProcessorArgs opt;
    opt.app_name = u"TSProcessorGraphTest::NoDispatchPoint";
    opt.setLinearChain(Craft(100, 50), {{u"count", {}}}, Memory);
    TSUNIT_EQUAL(1, opt.branches.size());
    TSUNIT_EQUAL(0, opt.dispatches.size());
    TSUNIT_EQUAL(3, opt.pluginCount());

    Output output;
    ts::AsyncReport log(LogLevel());
    ts::TSProcessor tsproc(log);
    RegisterOutput(tsproc, output, 2);

    TSUNIT_ASSERT(tsproc.start(opt));
    tsproc.waitForTermination();

    TSUNIT_EQUAL(2, output.plugin_index);
    TSUNIT_EQUAL(50, output.packets.size());
    TSUNIT_EQUAL(50, CountPID(output.packets, 100));
    TSUNIT_ASSERT(ContiguousCC(output.packets, 100));
}


//----------------------------------------------------------------------------
// Analysis of command lines.
//----------------------------------------------------------------------------

TSUNIT_DEFINE_TEST(CommandLine)
{
    // Linear chain, same as v3, with default input and output.
    {
        Options opt({u"-P", u"count"});
        TSUNIT_ASSERT(opt.valid);
        TSUNIT_EQUAL(1, opt.tsp_args.branches.size());
        TSUNIT_EQUAL(0, opt.tsp_args.dispatches.size());
        TSUNIT_EQUAL(u"file", opt.tsp_args.branches[0].begin.plugin.name);
        TSUNIT_EQUAL(u"count", opt.tsp_args.branches[0].plugins[0].name);
        TSUNIT_EQUAL(u"file", opt.tsp_args.branches[0].end.plugin.name);
    }

    // One dispatch point with two inputs and two outputs.
    {
        Options opt({u"-I", u"craft", u"--pid", u"100",
                     u"-E", u"a", u"--primary", u"--live",
                     u"-I", u"craft", u"--pid", u"200",
                     u"-P", u"count",
                     u"-E", u"a",
                     u"-B", u"a",
                     u"-O", u"drop",
                     u"-B", u"a", u"--lossy",
                     u"-P", u"count",
                     u"-O", u"drop"});
        TSUNIT_ASSERT(opt.valid);
        const auto& br(opt.tsp_args.branches);
        TSUNIT_EQUAL(4, br.size());
        TSUNIT_EQUAL(1, opt.tsp_args.dispatches.size());
        TSUNIT_EQUAL(6, opt.tsp_args.pluginCount());
        TSUNIT_ASSERT(opt.tsp_args.dispatches.contains(u"a"));
        TSUNIT_ASSERT(opt.tsp_args.dispatches[u"a"].input_mode == ts::DispatchInputMode::LIVE);

        TSUNIT_ASSERT(!br[0].begin.isDispatch());
        TSUNIT_EQUAL(u"craft", br[0].begin.plugin.name);
        TSUNIT_ASSERT(br[0].end.isDispatch());
        TSUNIT_EQUAL(u"a", br[0].end.dispatch);
        TSUNIT_ASSERT(br[0].end.input_args.primary);

        TSUNIT_EQUAL(1, br[1].plugins.size());
        TSUNIT_ASSERT(br[1].end.isDispatch());
        TSUNIT_ASSERT(!br[1].end.input_args.primary);

        TSUNIT_ASSERT(br[2].begin.isDispatch());
        TSUNIT_ASSERT(br[2].begin.output_args.mode == ts::DispatchOutputMode::SYNC);
        TSUNIT_EQUAL(u"drop", br[2].end.plugin.name);

        TSUNIT_ASSERT(br[3].begin.isDispatch());
        TSUNIT_ASSERT(br[3].begin.output_args.mode == ts::DispatchOutputMode::LOSSY);
        TSUNIT_EQUAL(1, br[3].plugins.size());

        Debug() << "TSProcessorGraphTest::CommandLine: " << opt.tsp_args.graphToString() << std::endl;
    }
}

TSUNIT_DEFINE_TEST(CommandLineErrors)
{
    // Two input plugins without dispatch point.
    TSUNIT_ASSERT(!Options({u"-I", u"null", u"-I", u"null"}).valid);

    // Invalid options of dispatch points (must not exit the application).
    TSUNIT_ASSERT(!Options({u"-I", u"null", u"-E", u"a", u"--foo", u"-B", u"a", u"-O", u"drop"}).valid);
    TSUNIT_ASSERT(!Options({u"-I", u"null", u"-E", u"a", u"--live", u"--mix", u"-B", u"a", u"-O", u"drop"}).valid);
    TSUNIT_ASSERT(!Options({u"-I", u"null", u"-E", u"a", u"-B", u"a", u"--lossy", u"--deadly", u"-O", u"drop"}).valid);

    // Global options of a dispatch point in two inputs.
    TSUNIT_ASSERT(!Options({u"-I", u"null", u"-E", u"a", u"--mix", u"-I", u"null", u"-E", u"a", u"--live", u"-B", u"a", u"-O", u"drop"}).valid);
}


//----------------------------------------------------------------------------
// One dispatch point with two inputs and two outputs.
//----------------------------------------------------------------------------

TSUNIT_DEFINE_TEST(TwoInputsTwoOutputs)
{
    // Graph:   craft (pid 100) -E a  ┐            ┌ -B a memory
    //                                ├ dispatch a ┤
    //          craft (pid 200) -E a  ┘            └ -B a memory
    // Global plugin numbering: 0: craft, 1: craft, 2: memory, 3: memory.
    ts::TSProcessorArgs opt;
    opt.app_name = u"TSProcessorGraphTest::TwoInputsTwoOutputs";
    opt.addBranch(Craft(100, 50), {}, ts::BranchEndPointArgs::DispatchInput(u"a"));
    opt.addBranch(Craft(200, 30), {}, ts::BranchEndPointArgs::DispatchInput(u"a"));
    opt.addBranch(ts::BranchEndPointArgs::DispatchOutput(u"a"), {}, Memory);
    opt.addBranch(ts::BranchEndPointArgs::DispatchOutput(u"a"), {}, Memory);
    TSUNIT_EQUAL(4, opt.branches.size());
    TSUNIT_EQUAL(1, opt.dispatches.size());
    TSUNIT_EQUAL(4, opt.pluginCount());

    Output out1, out2;
    ts::AsyncReport log(LogLevel());
    ts::TSProcessor tsproc(log);
    RegisterOutput(tsproc, out1, 2);
    RegisterOutput(tsproc, out2, 3);

    TSUNIT_ASSERT(tsproc.start(opt));
    // The dispatch point may have already switched to the second input.
    TSUNIT_ASSERT(tsproc.currentInput(u"a") < 2);
    TSUNIT_EQUAL(ts::NPOS, tsproc.currentInput(u"foo"));
    tsproc.waitForTermination();

    // Sequential mode: all packets from first input, then all packets from second input.
    for (const auto* out : {&out1, &out2}) {
        TSUNIT_EQUAL(80, out->packets.size());
        TSUNIT_EQUAL(50, CountPID(out->packets, 100));
        TSUNIT_EQUAL(30, CountPID(out->packets, 200));
        TSUNIT_ASSERT(ContiguousCC(out->packets, 100));
        TSUNIT_ASSERT(ContiguousCC(out->packets, 200));
        if (out->packets.size() == 80) {
            TSUNIT_EQUAL(100, out->packets[0].getPID());
            TSUNIT_EQUAL(100, out->packets[49].getPID());
            TSUNIT_EQUAL(200, out->packets[50].getPID());
            TSUNIT_EQUAL(200, out->packets[79].getPID());
        }
    }
    TSUNIT_EQUAL(2, out1.plugin_index);
    TSUNIT_EQUAL(3, out2.plugin_index);
}

TSUNIT_DEFINE_TEST(TwoInputsTwoOutputsMix)
{
    ts::TSProcessorArgs opt;
    opt.app_name = u"TSProcessorGraphTest::TwoInputsTwoOutputsMix";
    opt.addBranch(Craft(100, 50), {}, ts::BranchEndPointArgs::DispatchInput(u"a"));
    opt.addBranch(Craft(200, 30), {}, ts::BranchEndPointArgs::DispatchInput(u"a"));
    opt.addBranch(ts::BranchEndPointArgs::DispatchOutput(u"a"), {}, Memory);
    opt.addBranch(ts::BranchEndPointArgs::DispatchOutput(u"a"), {{u"count", {}}}, Memory);
    opt.dispatches[u"a"].input_mode = ts::DispatchInputMode::MIX;
    TSUNIT_EQUAL(5, opt.pluginCount());

    // Global plugin numbering: 0: craft, 1: craft, 2: memory, 3: count, 4: memory.
    Output out1, out2;
    ts::AsyncReport log(LogLevel());
    ts::TSProcessor tsproc(log);
    RegisterOutput(tsproc, out1, 2);
    RegisterOutput(tsproc, out2, 4);

    TSUNIT_ASSERT(tsproc.start(opt));
    tsproc.waitForTermination();

    // Mix mode: the packets are interleaved in any order, but the order inside each input is preserved.
    for (const auto* out : {&out1, &out2}) {
        TSUNIT_EQUAL(80, out->packets.size());
        TSUNIT_EQUAL(50, CountPID(out->packets, 100));
        TSUNIT_EQUAL(30, CountPID(out->packets, 200));
        TSUNIT_ASSERT(ContiguousCC(out->packets, 100));
        TSUNIT_ASSERT(ContiguousCC(out->packets, 200));
    }

    // Both outputs received the same sequence.
    TSUNIT_ASSERT(out1.packets == out2.packets);
}


//----------------------------------------------------------------------------
// A dispatch point with one input and one output is optimized away.
//----------------------------------------------------------------------------

TSUNIT_DEFINE_TEST(OptimizedDispatchPoint)
{
    ts::TSProcessorArgs opt;
    opt.app_name = u"TSProcessorGraphTest::OptimizedDispatchPoint";
    opt.addBranch(Craft(100, 40), {{u"count", {}}}, ts::BranchEndPointArgs::DispatchInput(u"a"));
    opt.addBranch(ts::BranchEndPointArgs::DispatchOutput(u"a"), {{u"count", {}}}, Memory);

    // Global plugin numbering: 0: craft, 1: count, 2: count, 3: memory.
    Output output;
    ts::AsyncReport log(LogLevel());
    ts::TSProcessor tsproc(log);
    RegisterOutput(tsproc, output, 3);

    TSUNIT_ASSERT(tsproc.start(opt));
    tsproc.waitForTermination();

    TSUNIT_EQUAL(3, output.plugin_index);
    TSUNIT_EQUAL(40, output.packets.size());
    TSUNIT_EQUAL(40, CountPID(output.packets, 100));
    TSUNIT_ASSERT(ContiguousCC(output.packets, 100));
}
