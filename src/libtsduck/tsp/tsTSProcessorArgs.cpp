//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tsTSProcessorArgs.h"
#include "tsArgsWithPlugins.h"
#include "tsDispatchArgs.h"


//----------------------------------------------------------------------------
// Constructor.
//----------------------------------------------------------------------------

ts::TSProcessorArgs::TSProcessorArgs()
{
    // Non-standard defaults.
    control.receive_timeout = DEFAULT_CONTROL_TIMEOUT;
    control.reuse_port = false;
}


//----------------------------------------------------------------------------
// Define command line options in an Args.
//----------------------------------------------------------------------------

void ts::TSProcessorArgs::defineArgs(Args& args)
{
    control.defineServerArgs(args);

    args.option(u"add-input-stuffing", 'a', Args::STRING);
    args.help(u"add-input-stuffing", u"nullpkt/inpkt",
              u"Specify that <nullpkt> null TS packets must be automatically inserted "
              u"after every <inpkt> input TS packets. Both <nullpkt> and <inpkt> must "
              u"be non-zero integer values. This option is useful to artificially "
              u"increase the input bitrate by adding stuffing. Example: the option "
              u"\"-a 14/24\" adds 14 null packets every 24 input packets, effectively "
              u"turning a 24 Mb/s input stream (terrestrial) into a 38 Mb/s stream "
              u"(satellite).");

    args.option(u"add-start-stuffing", 0, Args::UNSIGNED);
    args.help(u"add-start-stuffing", u"count",
              u"Specify that <count> null TS packets must be automatically inserted "
              u"at the start of the processing, before what comes from the input plugin.");

    args.option(u"add-stop-stuffing", 0, Args::UNSIGNED);
    args.help(u"add-stop-stuffing", u"count",
              u"Specify that <count> null TS packets must be automatically inserted "
              u"at the end of the processing, after what comes from the input plugin.");

    args.option<BitRate>(u"bitrate", 'b');
    args.help(u"bitrate",
              u"Specify the input bitrate, in bits/seconds. By default, the input "
              u"bitrate is provided by the input plugin or by analysis of the PCR.");

    args.option<cn::seconds>(u"bitrate-adjust-interval");
    args.help(u"bitrate-adjust-interval",
              u"Specify the interval in seconds between bitrate adjustments, "
              u"ie. when the output bitrate is adjusted to the input one. "
              u"The default is " + UString::Chrono(cn::duration_cast<cn::seconds>(DEFAULT_BITRATE_INTERVAL)) + u". "
              u"Some output processors ignore this setting. Typically, ASI "
              u"or modulator devices use it, while file devices ignore it. "
              u"This option is ignored if --bitrate is specified. ");

    args.option(u"buffer-size-mb", 0, Args::POSITIVE, 0, 1, 0, 0, false, 6);
    args.help(u"buffer-size-mb",
              u"Specify the buffer size in mega-bytes. This is the size of "
              u"the buffer between the input and output devices. The default "
              u"is " + UString::Decimal(DEFAULT_BUFFER_SIZE / 1000000) + u" MB.");

    args.option(u"control", 0, Args::IPSOCKADDR_OA);
    args.help(u"control",
              u"Specify the TCP port on which tsp listens for control commands. "
              u"The optional address must be a local interface address to restrict the reception of control commands on this interface only. "
              u"If unspecified, no control commands are expected.");

    args.option(u"control-port", 0, Args::UINT16);
    args.help(u"control-port",
              u"Legacy option, superseded by --control.");

    args.option(u"control-local", 0, Args::IPADDR);
    args.help(u"control-local",
              u"Legacy option, superseded by --control.");

    args.option(u"control-reuse-port");
    args.help(u"control-reuse-port",
              u"Set the 'reuse port' socket option on the control TCP server port. "
              u"This option is not enabled by default to avoid accidentally running "
              u"two tsp commands with the same control port.");

    args.option(u"control-source", 0, Args::IPADDR);
    args.help(u"control-source",
              u"Specify a remote IP address which is allowed to send control commands. "
              u"By default, as a security precaution, without --control-tls and --control-token, only the local host is allowed to connect. "
              u"Several --control-source options are allowed.");

    args.option<cn::milliseconds>(u"control-timeout");
    args.help(u"control-timeout",
              u"Specify the reception timeout for control commands. "
              u"The default timeout is " + UString::Chrono(DEFAULT_CONTROL_TIMEOUT, true) + u".");

    args.option(u"drop-on-stalled-plugin");
    args.help(u"drop-on-stalled-plugin",
              u"When a plugin is in a stalled state (for instance when waiting to reconnect to an inaccessible peer), "
              u"drop all packets reaching this plugin instead of waiting for the stalled plugin to restart.");

    args.option<cn::milliseconds>(u"final-wait");
    args.help(u"final-wait",
              u"Wait the specified duration after the last input packet. "
              u"Zero means wait forever.");

    args.option(u"ignore-joint-termination", 'i');
    args.help(u"ignore-joint-termination",
              u"Ignore all --joint-termination options in plugins. "
              u"The idea behind \"joint termination\" is to terminate tsp when several "
              u"plugins have jointly terminated their processing. Some plugins have "
              u"a --joint-termination option. When set, the plugin executes until some "
              u"plugin-specific condition. When all plugins with --joint-termination set "
              u"have reached their termination condition, tsp terminates."
              u"\n\n"
              u"The option "
              u"--ignore-joint-termination disables the termination of tsp when all "
              u"plugins have reached their joint termination condition.");

    args.option(u"initial-input-packets", 0, Args::POSITIVE);
    args.help(u"initial-input-packets",
              u"Specify the number of packets to initially read in the buffer before starting the processing. "
              u"The initial load is used to evaluate the bitrate so that all subsequent plugins can have "
              u"a valid bitrate value from the beginning. "
              u"The default initial load is half the size of the global buffer.");

    args.option(u"log-plugin-index");
    args.help(u"log-plugin-index",
              u"In log messages, add the plugin index to the plugin name. "
              u"This can be useful if the same plugin is used several times "
              u"and all instances log many messages.");

    args.option<cn::milliseconds>(u"receive-timeout");
    args.help(u"receive-timeout",
              u"Specify a timeout for all input operations. "
              u"Equivalent to the same --receive-timeout options in some plugins. "
              u"By default, there is no input timeout.");

    args.option(u"max-flushed-packets", 0, Args::POSITIVE);
    args.help(u"max-flushed-packets",
              u"Specify the maximum number of packets to be processed before flushing "
              u"them to the next processor or the output. When the processing time "
              u"is high and some packets are lost, try decreasing this value. The default "
              u"is " + UString::Decimal(DEFAULT_MAX_FLUSH_PKT_OFFLINE) + u" packets in offline mode and " +
              UString::Decimal(DEFAULT_MAX_FLUSH_PKT_RT) + u" in real-time mode.");

    args.option(u"max-input-packets", 0, Args::POSITIVE);
    args.help(u"max-input-packets",
              u"Specify the maximum number of packets to be received at a time from "
              u"the input plug-in. By default, in offline mode, tsp reads as many packets "
              u"as it can, depending on the free space in the buffer. In real-time mode, "
              u"the default is " + UString::Decimal(DEFAULT_MAX_INPUT_PKT_RT) + u" packets.");

    args.option(u"max-output-packets", 0, Args::POSITIVE);
    args.help(u"max-output-packets",
              u"Specify the maximum number of packets to be sent at a time by the output plugin. "
              u"By default, tsp sends as many packets as available. "
              u"This option is useful only when an output plugin or device has problems with large output requests. "
              u"This option forces multiple smaller send operations.");

    args.option(u"realtime", 'r', Args::BOOLEAN, 0, 1, 0, 0, true); // optional bool value
    args.help(u"realtime",
              u"Specifies if tsp and all plugins should use default values for real-time "
              u"or offline processing. By default, if any plugin prefers real-time, the "
              u"real-time defaults are used. If no plugin prefers real-time, the offline "
              u"default are used. If -r or --realtime is used alone, the real-time defaults "
              u"are enforced. The explicit values 'no', 'false', 'off' are used to enforce "
              u"the offline defaults and the explicit values 'yes', 'true', 'on' are used "
              u"to enforce the real-time defaults.");
}


//----------------------------------------------------------------------------
// Load arguments from command line.
//----------------------------------------------------------------------------

bool ts::TSProcessorArgs::loadArgs(DuckContext& duck, Args& args)
{
    // Common parameters.
    app_name = args.appName();
    log_plugin_index = args.present(u"log-plugin-index");
    ignore_jt = args.present(u"ignore-joint-termination");
    drop_on_stalled = args.present(u"drop-on-stalled-plugin");

    // Get control port parameters.
    // Without proper authentication, the local host is the only allowed client by default.
    bool success = control.loadServerArgs(args, u"control") &&
        control.loadAllowedClients(args, u"control-source", !control.use_tls || control.auth_token.empty());

    // Legacy options when --control is not specified.
    if (!args.present(u"control")) {
        args.getIPValue(control.server_addr, u"control-local");
        control.server_addr.setPort(args.intValue<uint16_t>(u"control-port", 0));
    }
    else if (args.present(u"control-local") || args.present(u"control-port")) {
        args.error(u"--control-local and --control-port are legacy options, do not use with --control");
        success = false;
    }

    ts_buffer_size = args.intValue<size_t>(u"buffer-size-mb", DEFAULT_BUFFER_SIZE);
    args.getValue(fixed_bitrate, u"bitrate", 0);
    args.getChronoValue(bitrate_adj, u"bitrate-adjust-interval", DEFAULT_BITRATE_INTERVAL);
    args.getIntValue(max_flush_pkt, u"max-flushed-packets", 0);
    args.getIntValue(max_input_pkt, u"max-input-packets", 0);
    args.getIntValue(max_output_pkt, u"max-output-packets", NPOS); // unlimited by default
    args.getIntValue(init_input_pkt, u"initial-input-packets", 0);
    args.getIntValue(instuff_start, u"add-start-stuffing", 0);
    args.getIntValue(instuff_stop, u"add-stop-stuffing", 0);
    args.getOptionalBoolValue(realtime, u"realtime", true);
    args.getChronoValue(receive_timeout, u"receive-timeout");
    args.getChronoValue(final_wait, u"final-wait", cn::milliseconds(-1));
    args.getChronoValue(control.receive_timeout, u"control-timeout", DEFAULT_CONTROL_TIMEOUT);
    control.reuse_port = args.present(u"control-reuse-port");

    // Convert MB in MiB for buffer size for compatibility with original versions.
    ts_buffer_size = size_t((uint64_t(ts_buffer_size) * 1024 * 1024) / 1000000);

    // Decode --add-input-stuffing nullpkt/inpkt.
    instuff_nullpkt = instuff_inpkt = 0;
    if (args.present(u"add-input-stuffing") && !args.value(u"add-input-stuffing").scan(u"%d/%d", &instuff_nullpkt, &instuff_inpkt)) {
        args.error(u"invalid value for --add-input-stuffing, use \"nullpkt/inpkt\" format");
        success = false;
    }

    // Load all plugin descriptions.
    // The default input and output are the standard input and output files.
    ArgsWithPlugins* pargs = dynamic_cast<ArgsWithPlugins*>(&args);
    PluginOptions input, output;
    PluginOptionsVector plugins;
    if (pargs != nullptr) {
        pargs->getPlugin(input, PluginType::INPUT, u"file");
        pargs->getPlugin(output, PluginType::OUTPUT, u"file");
        pargs->getPlugins(plugins, PluginType::PROCESSOR);
    }
    else {
        input.set(u"file");
        output.set(u"file");
    }

    if (pargs != nullptr && pargs->hasDispatchPoints()) {
        // A graph of plugins.
        PluginOptions def_input(u"file"), def_output(u"file");
        if (pargs->pluginCount(PluginType::INPUT) == 0) {
            def_input = input; // default input from configuration file
        }
        if (pargs->pluginCount(PluginType::OUTPUT) == 0) {
            def_output = output; // default output from configuration file
        }
        success = loadGraph(args, pargs->segments(), def_input, def_output) && success;
    }
    else if (pargs != nullptr && (pargs->pluginCount(PluginType::INPUT) > 1 || pargs->pluginCount(PluginType::OUTPUT) > 1)) {
        args.error(u"more than one input or output plugin require dispatch points (options -E and -B)");
        success = false;
    }
    else {
        // A simple chain of plugins, as in TSDuck version 3.
        setLinearChain(input, plugins, output);
    }

    // Get default options for TSDuck contexts in each plugin.
    duck.saveArgs(duck_args);

    return success;
}


//----------------------------------------------------------------------------
// Apply default values to options which were not specified.
//----------------------------------------------------------------------------

void ts::TSProcessorArgs::applyDefaults(bool rt)
{
    if (max_flush_pkt == 0) {
        max_flush_pkt = rt ? DEFAULT_MAX_FLUSH_PKT_RT : DEFAULT_MAX_FLUSH_PKT_OFFLINE;
    }
    if (max_input_pkt == 0) {
        max_input_pkt = rt ? DEFAULT_MAX_INPUT_PKT_RT: DEFAULT_MAX_INPUT_PKT_OFFLINE;
    }
}


//----------------------------------------------------------------------------
// Description of the graph of plugins.
//----------------------------------------------------------------------------

void ts::TSProcessorArgs::setLinearChain(const PluginOptions& input, const PluginOptionsVector& plugins, const PluginOptions& output)
{
    branches.clear();
    dispatches.clear();
    addBranch(BranchEndPointArgs(input), plugins, BranchEndPointArgs(output));
}

void ts::TSProcessorArgs::addBranch(const BranchEndPointArgs& begin, const PluginOptionsVector& plugins, const BranchEndPointArgs& end)
{
    branches.emplace_back(begin, plugins, end);
    // Make sure that all referenced dispatch points exist, with default options.
    if (begin.isDispatch()) {
        dispatches[begin.dispatch];
    }
    if (end.isDispatch()) {
        dispatches[end.dispatch];
    }
}

size_t ts::TSProcessorArgs::pluginCount() const
{
    size_t count = 0;
    for (const auto& br : branches) {
        count += br.plugins.size() + (br.begin.isDispatch() ? 0 : 1) + (br.end.isDispatch() ? 0 : 1);
    }
    return count;
}

ts::UString ts::TSProcessorArgs::graphToString() const
{
    UStringVector list;
    for (const auto& br : branches) {
        list.push_back(br.toString());
    }
    return UString::Join(list, u" ");
}


//----------------------------------------------------------------------------
// Load the description of the graph from the segments of the command line.
//----------------------------------------------------------------------------

bool ts::TSProcessorArgs::loadGraph(Args& args, const std::vector<ArgsWithPlugins::Segment>& segments, const PluginOptions& default_input, const PluginOptions& default_output)
{
    using SegmentType = ArgsWithPlugins::SegmentType;

    branches.clear();
    dispatches.clear();

    bool success = true;
    bool open = false;  // a branch is currently open
    BranchArgs current;
    std::set<UString> input_globals; // dispatch points with global input options already found

    for (size_t i = 0; i < segments.size(); ++i) {
        const auto& seg(segments[i]);
        const bool is_begin = seg.type == SegmentType::INPUT || seg.type == SegmentType::DISPATCH_OUTPUT;

        // Open a new branch.
        if (!open) {
            if (is_begin) {
                current = BranchArgs();
            }
            else if (i == 0) {
                // First segment is neither -I nor -B: default input plugin.
                current = BranchArgs(BranchEndPointArgs(default_input), PluginOptionsVector(), BranchEndPointArgs());
            }
            else {
                args.error(u"a branch must start with -I or -B, found %s", seg.options.name);
                success = false;
                continue;
            }
            open = true;
        }
        else if (is_begin) {
            args.error(u"a branch must end with -O or -E before %s", seg.options.name);
            success = false;
            current = BranchArgs();
        }

        switch (seg.type) {
            case SegmentType::INPUT: {
                current.begin = BranchEndPointArgs(seg.options);
                break;
            }
            case SegmentType::DISPATCH_OUTPUT: {
                DispatchOutputArgs opts(app_name);
                opts.delegateReport(&args);
                UStringVector oargs(seg.options.args);
                oargs.insert(oargs.begin(), seg.options.name);
                if (!opts.analyze(u"-B", oargs, false)) {
                    success = false;
                }
                current.begin = BranchEndPointArgs::Dispatch(seg.options.name);
                success = opts.getOptions(current.begin.output_args) && !opts.gotErrors() && success;
                dispatches[seg.options.name];
                break;
            }
            case SegmentType::PROCESSOR: {
                current.plugins.push_back(seg.options);
                break;
            }
            case SegmentType::OUTPUT: {
                current.end = BranchEndPointArgs(seg.options);
                branches.push_back(current);
                open = false;
                break;
            }
            case SegmentType::DISPATCH_INPUT: {
                DispatchInputArgs opts(app_name);
                opts.delegateReport(&args);
                UStringVector iargs(seg.options.args);
                iargs.insert(iargs.begin(), seg.options.name);
                if (!opts.analyze(u"-E", iargs, false)) {
                    success = false;
                }
                current.end = BranchEndPointArgs::Dispatch(seg.options.name);
                DispatchArgs global;
                if (opts.getOptions(current.end.input_args, global)) {
                    // Global input options of the dispatch point.
                    if (input_globals.contains(seg.options.name)) {
                        args.error(u"global options of dispatch point \"%s\" must be grouped in one -E", seg.options.name);
                        success = false;
                    }
                    input_globals.insert(seg.options.name);
                    dispatches[seg.options.name] = global;
                }
                else {
                    dispatches[seg.options.name];
                }
                success = success && !opts.gotErrors();
                branches.push_back(current);
                open = false;
                break;
            }
            default: {
                // Shouldn't get there.
                assert(false);
                break;
            }
        }
    }

    // Last branch, without output: default output plugin.
    if (open) {
        current.end = BranchEndPointArgs(default_output);
        branches.push_back(current);
    }

    return success;
}


//----------------------------------------------------------------------------
// Name of the DOT node for a dispatch point.
//----------------------------------------------------------------------------

ts::UString ts::TSProcessorArgs::DispatchNodeToDot(const UString& name)
{
    // Use a quoted DOT identifier, the name of a dispatch point can be any string.
    return u"\"dispatch:" + name.toJSON() + u"\"";
}


//----------------------------------------------------------------------------
// Format the description of the graph as a Graphviz DOT file.
//----------------------------------------------------------------------------

bool ts::TSProcessorArgs::graphToDot(Report& report, const fs::path& filename) const
{
    if (filename.empty() || filename == u"-") {
        graphToDot(std::cout);
        return true;
    }
    std::ofstream out(filename);
    if (out) {
        graphToDot(out);
        return true;
    }
    else {
        report.error(u"error creating dot-format file %s", filename);
        return false;
    }
}


//----------------------------------------------------------------------------
// Format the description of the graph as a Graphviz DOT file.
//----------------------------------------------------------------------------

void ts::TSProcessorArgs::graphToDot(std::ostream& out) const
{
    out << "digraph tsp {" << std::endl
        << "    rankdir = LR;" << std::endl
        << "    node [shape = box];" << std::endl;

    // Dispatch points.
    for (const auto& it : dispatches) {
        out << "    " << DispatchNodeToDot(it.first) << " [shape = ellipse, label = \"" << it.first.toJSON() << "\"];" << std::endl;
    }

    // Plugins in all branches, numbered in command line order.
    size_t index = 0;
    for (const auto& br : branches) {
        ts::UString previous;
        if (br.begin.isDispatch()) {
            previous = DispatchNodeToDot(br.begin.dispatch);
        }
        else {
            previous = ts::UString::Format(u"plugin_%d", index);
            out << "    " << previous << " [label = \"" << index++ << ": Input\\n" << br.begin.plugin.name.toJSON() << "\"];" << std::endl;
        }
        for (const auto& pl : br.plugins) {
            const ts::UString current(ts::UString::Format(u"plugin_%d", index));
            out << "    " << current << " [label = \"" << index++ << ": Processor\\n" << pl.name.toJSON() << "\"];" << std::endl
                      << "    " << previous << " -> " << current << ";" << std::endl;
            previous = current;
        }
        ts::UString current;
        if (br.end.isDispatch()) {
            current = DispatchNodeToDot(br.end.dispatch);
        }
        else {
            current = ts::UString::Format(u"plugin_%d", index);
            out << "    " << current << " [label = \"" << index++ << ": Output\\n" << br.end.plugin.name.toJSON() << "\"];" << std::endl;
        }
        out << "    " << previous << " -> " << current << ";" << std::endl;
    }
    out << "}" << std::endl;
}


//----------------------------------------------------------------------------
// Format the description of the graph as a Graphviz draw.io XML file.
//----------------------------------------------------------------------------

bool ts::TSProcessorArgs::graphToDrawio(Report& report, const fs::path& filename) const
{
    if (filename.empty() || filename == u"-") {
        graphToDrawio(std::cout);
        return true;
    }
    std::ofstream out(filename);
    if (out) {
        graphToDrawio(out);
        return true;
    }
    else {
        report.error(u"error creating draw.io file %s", filename);
        return false;
    }
}


//----------------------------------------------------------------------------
// Internal description of the layout of a draw.io diagram.
//----------------------------------------------------------------------------

namespace {

    // The draw.io diagram is a grid of columns.
    // Each plugin or dispatch point uses one column.
    // All plugins in a branch have the same vertical position.

    // Layout constants, in pixels.
    constexpr int NODE_HEIGHT = 40;      // Height of a plugin or dispatch point.
    constexpr int MIN_NODE_WIDTH = 100;  // Minimum width of a plugin or dispatch point.
    constexpr int CHAR_WIDTH = 7;        // Approximate width of a character.
    constexpr int COLUMN_GAP = 60;       // Horizontal space between two columns.
    constexpr int ROW_HEIGHT = 80;       // Vertical distance between the centers of two adjacent rows.
    constexpr int MARGIN = 40;           // Margin around the diagram.

    // Graphic styles, same as images/xml-class-diagram.drawio.
    constexpr const char* NODE_STYLE = "html=1;whiteSpace=wrap;fillColor=#4C956C;fontSize=10;fontFamily=Verdana;strokeColor=#2C6E49;fontColor=#FFFFFF;";
    constexpr const char* EDGE_STYLE = "html=1;verticalAlign=bottom;endArrow=block;curved=0;rounded=0;"
                                       "exitX=1;exitY=0.5;exitDx=0;exitDy=0;exitPerimeter=0;"
                                       "entryX=0;entryY=0.5;entryDx=0;entryDy=0;entryPerimeter=0;"
                                       "fontFamily=Verdana;fontSize=10;strokeColor=#2C6E49;";

    // Position of a dispatch point.
    struct DispatchLayout
    {
        ts::UString id {};      // Cell id in the draw.io file.
        int         column = 0;
        int         y = 0;      // Vertical center.
    };

    // Position of all plugins in a branch.
    struct BranchLayout
    {
        std::vector<std::pair<const char*, ts::UString>> nodes {};  // Type and name of plugins, including input and output.
        size_t index = 0;       // Index of first plugin, in command line order.
        int    column = 0;      // Column of first plugin.
        int    y = 0;           // Vertical center.
        bool   placed = false;

        // Column after the last plugin.
        int endColumn() const { return column + int(nodes.size()); }
    };

    // Allocation of horizontal areas in the diagram, without overlap.
    class AreaAllocator
    {
    public:
        // Allocate a row in columns first to last, as close as possible to the preferred vertical position.
        // With down_only, never allocate above the preferred position. Return the actual vertical position.
        int allocate(int first, int last, int preferred, bool down_only);
        int top() const { return _top; }
        int bottom() const { return _bottom; }

    private:
        struct Area { int first, last, y; };
        std::vector<Area> _areas {};
        int _top = 0;
        int _bottom = -ROW_HEIGHT;

        bool isFree(int first, int last, int y) const
        {
            return std::none_of(_areas.begin(), _areas.end(), [=](const Area& a) {
                return first <= a.last && last >= a.first && std::abs(y - a.y) < ROW_HEIGHT;
            });
        }
    };

    // Allocate a row in columns first to last, as close as possible to the preferred vertical position.
    // With down_only, never allocate above the preferred position. Return the actual vertical position.
    int AreaAllocator::allocate(int first, int last, int preferred, bool down_only)
    {
        int y = preferred;
        // There is nothing to allocate when the range of columns is empty (two directly connected dispatch points).
        if (first <= last) {
            for (int distance = 0; ; distance += ROW_HEIGHT / 2) {
                if (isFree(first, last, y = preferred + distance) || (!down_only && isFree(first, last, y = preferred - distance))) {
                    break;
                }
            }
            _areas.push_back({first, last, y});
        }
        _top = std::min(_top, y);
        _bottom = std::max(_bottom, y);
        return y;
    }
}


//----------------------------------------------------------------------------
// Format the description of the graph as a draw.io XML file.
//----------------------------------------------------------------------------

void ts::TSProcessorArgs::graphToDrawio(std::ostream& out) const
{
    // Collect all dispatch points and plugins. Plugins are numbered in command line order.
    std::map<UString, DispatchLayout> dlayouts;
    std::vector<BranchLayout> blayouts(branches.size());
    size_t max_length = 0;
    size_t plugin_index = 0;

    for (const auto& it : dispatches) {
        dlayouts[it.first];
    }
    for (size_t i = 0; i < branches.size(); ++i) {
        const auto& br(branches[i]);
        auto& bl(blayouts[i]);
        if (br.begin.isDispatch()) {
            dlayouts[br.begin.dispatch];
        }
        else {
            bl.nodes.emplace_back("Input", br.begin.plugin.name);
        }
        for (const auto& pl : br.plugins) {
            bl.nodes.emplace_back("Processor", pl.name);
        }
        if (br.end.isDispatch()) {
            dlayouts[br.end.dispatch];
        }
        else {
            bl.nodes.emplace_back("Output", br.end.plugin.name);
        }
        bl.index = plugin_index;
        plugin_index += bl.nodes.size();
        for (const auto& node : bl.nodes) {
            max_length = std::max(max_length, node.second.length());
        }
    }
    size_t dispatch_index = 0;
    for (auto& it : dlayouts) {
        it.second.id.format(u"dispatch_%d", dispatch_index++);
        max_length = std::max(max_length, it.first.length());
    }

    // Compute the column of each dispatch point: longest path from the inputs. The number of iterations is
    // bounded by the number of dispatch points, meaning that this terminates even if the graph has loops
    // (invalid graph, but not yet checked at this stage).
    for (size_t pass = 0; pass < dlayouts.size(); ++pass) {
        for (size_t i = 0; i < branches.size(); ++i) {
            const auto& br(branches[i]);
            auto& bl(blayouts[i]);
            if (br.begin.isDispatch()) {
                bl.column = dlayouts[br.begin.dispatch].column + 1;
            }
            if (br.end.isDispatch()) {
                int& column(dlayouts[br.end.dispatch].column);
                column = std::max(column, bl.endColumn());
            }
        }
    }
    for (size_t i = 0; i < branches.size(); ++i) {
        const auto& br(branches[i]);
        auto& bl(blayouts[i]);
        if (br.begin.isDispatch()) {
            bl.column = dlayouts[br.begin.dispatch].column + 1;
        }
        else if (br.end.isDispatch()) {
            // Keep the input branches close to their dispatch point.
            bl.column = dlayouts[br.end.dispatch].column - int(bl.nodes.size());
        }
    }

    // Allocate the vertical position of a branch. If the branch ends on a distant dispatch point,
    // also reserve the space for the arrow up to that dispatch point.
    AreaAllocator areas;
    const auto placeBranch = [&](size_t i, int preferred, bool down_only) {
        auto& bl(blayouts[i]);
        int end_column = bl.endColumn();
        if (branches[i].end.isDispatch()) {
            end_column = std::max(end_column, dlayouts[branches[i].end.dispatch].column);
        }
        bl.y = areas.allocate(bl.column, end_column - 1, preferred, down_only);
        bl.placed = true;
        return bl.y;
    };

    // Compute the vertical positions, one dispatch point after the other, from left to right.
    std::vector<std::pair<const UString, DispatchLayout>*> sorted;
    for (auto& it : dlayouts) {
        sorted.push_back(&it);
    }
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto* a, const auto* b) { return a->second.column < b->second.column; });

    for (auto* it : sorted) {
        const UString& name(it->first);
        DispatchLayout& dl(it->second);

        // Branches which are connected to this dispatch point. The input branches which start
        // from another dispatch point are already placed, except when there is a loop.
        std::vector<size_t> new_inputs, outputs;
        int input_count = 0;
        int input_sum = 0;
        int next_y = std::numeric_limits<int>::min();
        for (size_t i = 0; i < branches.size(); ++i) {
            if (branches[i].end.dispatch == name) {
                if (blayouts[i].placed) {
                    input_count++;
                    input_sum += blayouts[i].y;
                    next_y = std::max(next_y, blayouts[i].y + ROW_HEIGHT);
                }
                else if (!branches[i].begin.isDispatch()) {
                    new_inputs.push_back(i);
                }
            }
            if (branches[i].begin.dispatch == name) {
                outputs.push_back(i);
            }
        }
        if (input_count == 0) {
            next_y = areas.bottom() + ROW_HEIGHT;
        }

        // Place the input branches from top to bottom.
        for (size_t i : new_inputs) {
            const int y = placeBranch(i, next_y, true);
            input_count++;
            input_sum += y;
            next_y = y + ROW_HEIGHT;
        }

        // The dispatch point is vertically centered on its inputs.
        dl.y = areas.allocate(dl.column, dl.column, input_count == 0 ? next_y : input_sum / input_count, false);

        // The output branches are vertically centered on the dispatch point.
        next_y = dl.y - (int(outputs.size()) - 1) * ROW_HEIGHT / 2;
        for (size_t n = 0; n < outputs.size(); ++n) {
            next_y = placeBranch(outputs[n], next_y, n > 0) + ROW_HEIGHT;
        }
    }

    // Place the remaining branches, without dispatch point.
    for (size_t i = 0; i < branches.size(); ++i) {
        if (!blayouts[i].placed) {
            placeBranch(i, areas.bottom() + ROW_HEIGHT, true);
        }
    }

    // All nodes have the same width, aligned on the draw.io grid.
    const int width = std::max(MIN_NODE_WIDTH, 10 * ((int(max_length) * CHAR_WIDTH + 39) / 10));
    const auto columnToX = [=](int column) { return MARGIN + column * (width + COLUMN_GAP); };
    const auto rowToY = [&](int y) { return MARGIN + NODE_HEIGHT / 2 + y - areas.top(); };

    // Labels are HTML text inside an XML attribute: names are escaped for HTML, then the complete label is escaped for XML.
    const UString special(u"<>&\"");
    const auto drawNode = [&](const UString& id, const UString& html, const char* shape, int column, int y) {
        out << "        <mxCell id=\"" << id << "\" parent=\"1\" style=\"" << shape << NODE_STYLE
            << "\" value=\"" << html.toHTML(special) << "\" vertex=\"1\">" << std::endl
            << "          <mxGeometry height=\"" << NODE_HEIGHT << "\" width=\"" << width
            << "\" x=\"" << columnToX(column) << "\" y=\"" << (rowToY(y) - NODE_HEIGHT / 2) << "\" as=\"geometry\" />" << std::endl
            << "        </mxCell>" << std::endl;
    };

    // Draw an arrow between two nodes, with optional intermediate points.
    size_t edge_index = 0;
    const auto drawEdge = [&](const UString& source, const UString& target, const std::vector<std::pair<int, int>>& points) {
        out << "        <mxCell id=\"edge_" << edge_index++ << "\" edge=\"1\" parent=\"1\" source=\"" << source
            << "\" style=\"" << EDGE_STYLE << "\" target=\"" << target << "\" value=\"\">" << std::endl;
        if (points.empty()) {
            out << "          <mxGeometry relative=\"1\" as=\"geometry\" />" << std::endl;
        }
        else {
            out << "          <mxGeometry relative=\"1\" as=\"geometry\">" << std::endl
                << "            <Array as=\"points\">" << std::endl;
            for (const auto& pt : points) {
                out << "              <mxPoint x=\"" << pt.first << "\" y=\"" << pt.second << "\" />" << std::endl;
            }
            out << "            </Array>" << std::endl
                << "          </mxGeometry>" << std::endl;
        }
        out << "        </mxCell>" << std::endl;
    };

    out << "<mxfile host=\"TSDuck\">" << std::endl
        << "  <diagram name=\"tsp\" id=\"tsp\">" << std::endl
        << "    <mxGraphModel grid=\"1\" gridSize=\"10\" guides=\"1\" tooltips=\"1\" connect=\"1\" arrows=\"1\" fold=\"1\" "
        << "page=\"1\" pageScale=\"1\" pageWidth=\"1169\" pageHeight=\"827\" math=\"0\" shadow=\"0\">" << std::endl
        << "      <root>" << std::endl
        << "        <mxCell id=\"0\" />" << std::endl
        << "        <mxCell id=\"1\" parent=\"0\" />" << std::endl;

    // Dispatch points.
    for (const auto& it : dlayouts) {
        drawNode(it.second.id, it.first.toHTML(special), "ellipse;", it.second.column, it.second.y);
    }

    // Plugins and arrows in all branches.
    for (size_t i = 0; i < branches.size(); ++i) {
        const auto& br(branches[i]);
        const auto& bl(blayouts[i]);
        UString previous;
        if (br.begin.isDispatch()) {
            previous = dlayouts[br.begin.dispatch].id;
        }
        for (size_t n = 0; n < bl.nodes.size(); ++n) {
            const size_t index = bl.index + n;
            const UString current(UString::Format(u"plugin_%d", index));
            drawNode(current, UString::Format(u"%d: %s<br>%s", index, bl.nodes[n].first, bl.nodes[n].second.toHTML(special)), "", bl.column + int(n), bl.y);
            if (!previous.empty()) {
                drawEdge(previous, current, {});
            }
            previous = current;
        }
        if (br.end.isDispatch()) {
            const auto& target(dlayouts[br.end.dispatch]);
            std::vector<std::pair<int, int>> points;
            if (target.column > bl.endColumn()) {
                // Distant dispatch point: remain in the area of the branch up to the previous column.
                if (bl.nodes.empty()) {
                    points.emplace_back(columnToX(bl.column), rowToY(bl.y));
                }
                points.emplace_back(columnToX(target.column - 1) + width, rowToY(bl.y));
            }
            drawEdge(previous, target.id, points);
        }
    }

    out << "      </root>" << std::endl
        << "    </mxGraphModel>" << std::endl
        << "  </diagram>" << std::endl
        << "</mxfile>" << std::endl;
}
