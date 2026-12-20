//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tstspDispatchEventNotifier.h"
#include "tsTextFormatter.h"
#include "tsForkPipe.h"
#include "tsTime.h"


//----------------------------------------------------------------------------
// Constructor.
//----------------------------------------------------------------------------

ts::tsp::DispatchEventNotifier::DispatchEventNotifier(const UString& name, const DispatchArgs& args, Report& report) :
    _name(name),
    _args(args),
    _report(report)
{
}


//----------------------------------------------------------------------------
// Send command.
//----------------------------------------------------------------------------

bool ts::tsp::DispatchEventNotifier::sendCommand(const UString& event_name, const UString& other_parameters)
{
    UString command(_args.event_command);
    command.append(u" ");
    command.append(event_name);
    if (!other_parameters.empty()) {
        command.append(u" ");
        command.append(other_parameters);
    }
    if (!_args.event_user_data.empty()) {
        command.append(u" ");
        command.append(_args.event_user_data.toQuoted());
    }
    return ForkPipe::Launch(command, _report, ForkPipe::STDERR_ONLY, ForkPipe::STDIN_NONE);
}


//----------------------------------------------------------------------------
// Send UDP message.
//----------------------------------------------------------------------------

bool ts::tsp::DispatchEventNotifier::sendUDP(const UString& event_name, json::Object& object)
{
    // Open socket the first time.
    if (!_socket.isOpen()) {
        if (!_socket.open(_args.event_udp.generation()) ||
            !_socket.setDefaultDestination(_args.event_udp) ||
            (_args.event_local_address.hasAddress() && !_socket.setOutgoingMulticast(_args.event_local_address)) ||
            (_args.event_ttl > 0 && !_socket.setTTL(_args.event_ttl)))
        {
            _socket.close();
            return false;
        }
    }

    // Initialize a text formatter for one-liner.
    TextFormatter text(_report);
    text.setString();
    text.setEndOfLineMode(TextFormatter::EndOfLineMode::NONE);

    // Add common fields and format the JSON object.
    object.add(u"origin", u"tsduck");
    object.add(u"command", u"tsp");
    object.add(u"dispatch", _name);
    object.add(u"event", event_name);
    object.add(u"timestamp", Time::CurrentLocalTime().format());
    object.add(u"user-data", _args.event_user_data);
    object.print(text);
    const std::string line(text.toString().toUTF8());

    // Send the packet.
    return _socket.send(line.data(), line.size());
}


//----------------------------------------------------------------------------
// Signal a "new input" event.
//----------------------------------------------------------------------------

bool ts::tsp::DispatchEventNotifier::signalNewInput(size_t previous, size_t next)
{
    bool success = true;
    if (!_args.event_command.empty()) {
        success = sendCommand(u"newinput", UString::Format(u"%d %d", previous, next));
    }
    if (_args.event_udp.hasAddress() && _args.event_udp.hasPort()) {
        json::Object root;
        root.add(u"previous-input", previous);
        root.add(u"new-input", next);
        success = sendUDP(u"newinput", root) && success;
    }
    return success;
}
