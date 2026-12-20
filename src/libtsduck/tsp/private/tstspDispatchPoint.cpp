//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tstspDispatchPoint.h"


//----------------------------------------------------------------------------
// Constructor and destructor.
//----------------------------------------------------------------------------

ts::tsp::DispatchPoint::DispatchPoint(const UString& name, const DispatchArgs& args, Report& report) :
    Thread(ThreadAttributes().setPriority(ThreadAttributes::GetHighPriority()).setName(u"dispatch-" + name).setExitOnException(true)),
    _name(name),
    _args(args),
    _log(report.maxSeverity(), u"dispatch " + name + u": ", &report)
{
}

ts::tsp::DispatchPoint::~DispatchPoint()
{
    waitForTermination();
    for (auto port : _inputs) {
        delete port;
    }
    for (auto port : _outputs) {
        delete port;
    }
    _inputs.clear();
    _outputs.clear();
}


//----------------------------------------------------------------------------
// Add ports.
//----------------------------------------------------------------------------

ts::tsp::DispatchInputPort* ts::tsp::DispatchPoint::addInput(const DispatchInputLocalArgs& args)
{
    DispatchInputPort* port = new DispatchInputPort(this, _inputs.size(), args);
    _inputs.push_back(port);
    return port;
}

ts::tsp::DispatchOutputPort* ts::tsp::DispatchPoint::addOutput(const DispatchOutputLocalArgs& args)
{
    DispatchOutputPort* port = new DispatchOutputPort(this, _outputs.size(), args);
    _outputs.push_back(port);
    return port;
}


//----------------------------------------------------------------------------
// Prepare the dispatch point after all ports were added.
//----------------------------------------------------------------------------

bool ts::tsp::DispatchPoint::prepare(Report& report)
{
    if (_inputs.empty() || _outputs.empty()) {
        report.error(u"dispatch point \"%s\" must have at least one input (-E) and one output (-B)", _name);
        return false;
    }

    // Locate first and primary inputs.
    size_t first = NPOS;
    size_t primary = NPOS;
    for (size_t i = 0; i < _inputs.size(); ++i) {
        if (_inputs[i]->args.first) {
            if (first != NPOS) {
                report.error(u"dispatch point \"%s\" has more than one --first input", _name);
                return false;
            }
            first = i;
        }
        if (_inputs[i]->args.primary) {
            if (primary != NPOS) {
                report.error(u"dispatch point \"%s\" has more than one --primary input", _name);
                return false;
            }
            primary = i;
        }
    }
    _first_input = first != NPOS ? first : (primary != NPOS ? primary : 0);
    _current = _first_input;

    // With a primary input, there is always a receive timeout.
    cn::milliseconds timeout = _args.receive_timeout;
    if (primary != NPOS && timeout.count() <= 0) {
        timeout = DispatchArgs::DEFAULT_PRIMARY_TIMEOUT;
    }

    _selector.reset(InputSelector::Create(_args.input_mode, _inputs.size(), _first_input, primary, timeout));
    if (_args.hasEvents()) {
        _notifier = std::make_unique<DispatchEventNotifier>(_name, _args, _log);
    }
    _status.resize(_inputs.size());
    return true;
}


//----------------------------------------------------------------------------
// Notify the dispatch point thread.
//----------------------------------------------------------------------------

void ts::tsp::DispatchPoint::signal()
{
    std::lock_guard<std::mutex> lock(_mutex);
    _pending = true;
    _cond.notify_one();
}


//----------------------------------------------------------------------------
// Abort the dispatch point.
//----------------------------------------------------------------------------

void ts::tsp::DispatchPoint::abort()
{
    // Abort all ports. Each port locks its branch mutex. We must not hold our mutex here.
    for (auto port : _inputs) {
        port->abortPort();
    }
    for (auto port : _outputs) {
        port->abortPort();
    }

    // Then terminate the thread.
    std::lock_guard<std::mutex> lock(_mutex);
    _terminate = true;
    _cond.notify_one();
}


//----------------------------------------------------------------------------
// Remote input switching.
//----------------------------------------------------------------------------

bool ts::tsp::DispatchPoint::switchInput(size_t index)
{
    if (index >= _inputs.size()) {
        return false;
    }
    std::lock_guard<std::mutex> lock(_mutex);
    _switch_request = index;
    _pending = true;
    _cond.notify_one();
    return true;
}

void ts::tsp::DispatchPoint::nextInput()
{
    if (!_inputs.empty()) {
        switchInput((_current + 1) % _inputs.size());
    }
}

void ts::tsp::DispatchPoint::previousInput()
{
    if (!_inputs.empty()) {
        switchInput((_current + _inputs.size() - 1) % _inputs.size());
    }
}


//----------------------------------------------------------------------------
// Count active outputs.
//----------------------------------------------------------------------------

size_t ts::tsp::DispatchPoint::activeOutputs() const
{
    return std::count_if(_outputs.begin(), _outputs.end(), [](const DispatchOutputPort* p) { return p->state == DispatchPort::State::ACTIVE; });
}


//----------------------------------------------------------------------------
// Dispatch point thread.
//----------------------------------------------------------------------------

void ts::tsp::DispatchPoint::main()
{
    _log.debug(u"dispatch thread started, %d inputs, %d outputs", _inputs.size(), _outputs.size());

    const monotonic_time start = monotonic_time::clock::now();
    for (auto& st : _status) {
        st.last_received = start;
    }

    bool progress = true;
    bool closed = false;

    while (!closed) {
        bool terminate = false;
        size_t request = NPOS;

        // Wait for something to do. Never wait if the previous step made some progress.
        {
            std::unique_lock<std::mutex> lock(_mutex);
            if (!progress && !_pending && !_terminate) {
                const cn::milliseconds wait = _selector->maxWait(_status, monotonic_time::clock::now());
                if (wait.count() < 0) {
                    _cond.wait(lock, [this]() { return _pending || _terminate; });
                }
                else {
                    _cond.wait_for(lock, wait, [this]() { return _pending || _terminate; });
                }
            }
            _pending = false;
            terminate = _terminate;
            request = _switch_request;
            _switch_request = NPOS;
        }

        if (terminate) {
            _log.debug(u"dispatch thread aborted");
            break;
        }
        if (request != NPOS) {
            _selector->requestSwitch(request);
        }

        // Process the dispatch work without holding our mutex.
        progress = step(closed);
    }

    for (auto port : _inputs) {
        _log.debug(u"input %d: %'d packets, %'d dropped", port->portIndex(), port->packets, port->dropped);
    }
    for (auto port : _outputs) {
        _log.debug(u"output %d: %'d packets, %'d dropped", port->portIndex(), port->packets, port->dropped);
    }
    _log.debug(u"dispatch thread terminated");
}


//----------------------------------------------------------------------------
// Execute one dispatch step. Return true if some progress was made.
//----------------------------------------------------------------------------

bool ts::tsp::DispatchPoint::step(bool& closed)
{
    using State = DispatchPort::State;

    bool progress = false;
    const monotonic_time now = monotonic_time::clock::now();

    // Detect outputs which were aborted downstream.
    for (auto port : _outputs) {
        if (port->state == State::ACTIVE && port->getSlice().next_aborting) {
            _log.verbose(u"output %d aborted downstream", port->portIndex());
            port->state = State::DEAD;
            progress = true;
        }
    }

    // When all outputs are dead or completed, abort all inputs (propagate abort upstream).
    if (activeOutputs() == 0) {
        for (auto port : _inputs) {
            if (port->state == State::ACTIVE) {
                _log.debug(u"aborting input %d", port->portIndex());
                port->abortPort();
                port->state = State::DEAD;
            }
        }
        closed = true;
        return true;
    }

    // Get the status of all inputs.
    bool all_completed = true;
    BitRate mix_bitrate = 0;
    BitRateConfidence mix_confidence = BitRateConfidence::OVERRIDE;
    std::vector<DispatchPort::Slice> slices(_inputs.size());
    for (size_t i = 0; i < _inputs.size(); ++i) {
        DispatchInputPort* port = _inputs[i];
        if (port->state == State::ACTIVE) {
            slices[i] = port->getSlice();
            if (slices[i].count > 0) {
                _status[i].last_received = now;
            }
            else if (slices[i].input_end) {
                _log.debug(u"end of input %d", i);
                port->state = State::COMPLETED;
                progress = true;
            }
            _status[i].count = slices[i].count;
            mix_bitrate += slices[i].bitrate;
            mix_confidence = std::min(mix_confidence, slices[i].br_confidence);
        }
        _status[i].completed = port->state != State::ACTIVE;
        all_completed = all_completed && _status[i].completed;
    }

    // When all inputs are completed, propagate end of input to all outputs.
    if (all_completed) {
        const size_t cur = _current;
        const BitRate bitrate = cur < slices.size() ? slices[cur].bitrate : BitRate(0);
        const BitRateConfidence confidence = cur < slices.size() ? slices[cur].br_confidence : BitRateConfidence::LOW;
        for (auto port : _outputs) {
            if (port->state == State::ACTIVE) {
                _log.debug(u"end of output %d", port->portIndex());
                port->passPackets(0, bitrate, confidence, true, false);
                port->state = State::COMPLETED;
            }
        }
        closed = true;
        return true;
    }

    // Select the inputs to serve.
    _selector->select(_status, now, _serve, _drain);
    size_t previous = 0, next = 0;
    if (_selector->getSwitchEvent(previous, next)) {
        _log.verbose(u"switched from input %d to input %d", previous, next);
        // Give a complete receive timeout to the new input.
        _status[next].last_received = now;
        if (_notifier != nullptr) {
            _notifier->signalNewInput(previous, next);
        }
        progress = true;
    }
    _current = _selector->current();

    // Dispatch packets from the served inputs.
    const bool mix = _args.input_mode == DispatchInputMode::MIX;
    for (size_t i : _serve) {
        const BitRate bitrate = mix ? mix_bitrate : slices[i].bitrate;
        const BitRateConfidence confidence = mix ? mix_confidence : slices[i].br_confidence;
        if (dispatchInput(_inputs[i], bitrate, confidence)) {
            progress = true;
        }
    }

    // Drop packets from drained inputs.
    for (size_t i : _drain) {
        DispatchInputPort* port = _inputs[i];
        const DispatchPort::Slice slice(port->getSlice());
        if (slice.contiguous > 0) {
            port->dropped += slice.contiguous;
            port->passPackets(slice.contiguous, 0, BitRateConfidence::LOW, false, false);
            progress = true;
        }
    }

    return progress;
}


//----------------------------------------------------------------------------
// Dispatch packets from one input. Return true if some progress was made.
//----------------------------------------------------------------------------

bool ts::tsp::DispatchPoint::dispatchInput(DispatchInputPort* input, BitRate bitrate, BitRateConfidence br_confidence)
{
    using State = DispatchPort::State;

    // Packets which are available on input, up to the end of the circular buffer.
    const DispatchPort::Slice in(input->getSlice());
    if (in.contiguous == 0) {
        return false;
    }

    // Get the free space in all active outputs.
    class OutputState
    {
    public:
        DispatchOutputPort* port = nullptr;
        size_t first = 0;    // First free packet index in output buffer.
        size_t free = 0;     // Number of contiguous free packets.
        size_t copied = 0;   // Number of copied packets.
        bool   kill = false; // Deadly output must be terminated.
    };
    std::vector<OutputState> outs;
    outs.reserve(_outputs.size());

    size_t count = in.contiguous;
    for (auto port : _outputs) {
        if (port->state == State::ACTIVE) {
            const DispatchPort::Slice out(port->getSlice());
            if (out.next_aborting) {
                _log.verbose(u"output %d aborted downstream", port->portIndex());
                port->state = State::DEAD;
                continue;
            }
            if (port->args.mode == DispatchOutputMode::SYNC) {
                count = std::min(count, out.contiguous);
            }
            outs.push_back({port, out.first, out.contiguous, 0, false});
        }
    }
    if (outs.empty()) {
        // All outputs are dead, the next step will propagate the abort upstream.
        return true;
    }
    if (count == 0) {
        // At least one synchronous output is full, wait for free space.
        return false;
    }

    // Copy packets. We own the input slice and the free space in the output slices: no lock required.
    for (size_t n = 0; n < count; ++n) {
        const size_t in_index = in.first + n;
        const TSPacket* pkt = input->packet(in_index);
        if (pkt->b[0] == 0) {
            // Packet was dropped upstream, don't forward it.
            continue;
        }
        const TSPacketMetadata* mdata = input->metadata(in_index);
        for (auto& out : outs) {
            if (out.kill) {
                continue;
            }
            if (out.copied < out.free) {
                *out.port->packet(out.first + out.copied) = *pkt;
                *out.port->metadata(out.first + out.copied) = *mdata;
                out.copied++;
            }
            else if (out.port->args.mode == DispatchOutputMode::DEADLY) {
                out.kill = true;
                out.port->dropped++;
            }
            else {
                // Lossy output (a synchronous output cannot be full here).
                out.port->dropped++;
            }
        }
    }

    // Return the space to the head of the upstream branch.
    input->packets += count;
    input->passPackets(count, 0, BitRateConfidence::LOW, false, false);

    // Pass packets to the downstream branches.
    for (auto& out : outs) {
        out.port->packets += out.copied;
        if (out.kill) {
            _log.verbose(u"deadly output %d dropped packets, terminating this output", out.port->portIndex());
            out.port->passPackets(out.copied, bitrate, br_confidence, true, false);
            out.port->state = State::DEAD;
        }
        else if (out.copied > 0) {
            out.port->passPackets(out.copied, bitrate, br_confidence, false, false);
        }
    }
    return true;
}
