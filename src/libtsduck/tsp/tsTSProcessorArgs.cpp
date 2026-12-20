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
        report.error(u"error creating dot-format file %s", filename);
        return false;
    }
}


//----------------------------------------------------------------------------
// Format the description of the graph as a Graphviz draw.io XML file.
//----------------------------------------------------------------------------

void ts::TSProcessorArgs::graphToDrawio(std::ostream& out) const
{
    //@@@@
}
