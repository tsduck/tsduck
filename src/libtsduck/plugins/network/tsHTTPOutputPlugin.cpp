//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tsHTTPOutputPlugin.h"
#include "tsPluginRepository.h"

TS_REGISTER_OUTPUT_PLUGIN(u"http", ts::HTTPOutputPlugin);


//----------------------------------------------------------------------------
// Constructor
//----------------------------------------------------------------------------

ts::HTTPOutputPlugin::HTTPOutputPlugin(TSP* tsp_) :
    OutputPlugin(tsp_, u"Act as an HTTP server and send TS packets to the incoming client", u"[options]")
{
    setIntro(u"The implemented HTTP server is rudimentary. "
             u"No SSL/TLS is supported, only the http: protocol is accepted.\n\n"
             u"Only one client is accepted at a time. "
             u"By default, tsp terminates if the client disconnects (see option --multiple-clients).\n\n"
             u"The request \"GET /\" returns the transport stream content. "
             u"All other requests are considered as invalid (see option --ignore-bad-request). "
             u"There is no Content-Length response header since the size of the returned TS is unknown. "
             u"The server disconnects at the end of the data. There is no Keep-Alive.");

    option(u"buffer-size", 0, UNSIGNED);
    help(u"buffer-size",
         u"Specifies the TCP socket send buffer size to the client connection (socket option).");

    option(u"ignore-bad-request");
    help(u"ignore-bad-request",
         u"Ignore invalid HTTP requests and unconditionally send the transport stream.");

    option(u"multiple-clients", 'm');
    help(u"multiple-clients",
         u"Specifies that the server handle multiple clients, one after the other. "
         u"By default, the plugin terminates the tsp session when the first client disconnects.");

    option(u"no-reuse-port");
    help(u"no-reuse-port",
         u"Disable the reuse port socket option. Do not use unless completely necessary.");

    option(u"server", 's', IPSOCKADDR_OA, 1, 1);
    help(u"server",
         u"Specifies the local TCP port on which the plugin listens for incoming HTTP connections. "
         u"This option is mandatory. "
         u"This plugin accepts only one HTTP connection at a time. "
         u"When present, the optional address shall specify a local IP address or host name. "
         u"By default, the server listens on all local interfaces.");
}


//----------------------------------------------------------------------------
// Get command line options.
//----------------------------------------------------------------------------

bool ts::HTTPOutputPlugin::getOptions()
{
    _reuse_port = !present(u"no-reuse-port");
    _multiple_clients = present(u"multiple-clients");
    _ignore_bad_request = present(u"ignore-bad-request");
    getSocketValue(_server_address, u"server");
    getIntValue(_tcp_buffer_size, u"buffer-size");
    return true;
}


//----------------------------------------------------------------------------
// Start method.
//----------------------------------------------------------------------------

bool ts::HTTPOutputPlugin::start()
{
    if (!_server.open(_server_address.hasAddress() ? _server_address.generation() : IP::Any)) {
        return false;
    }
    if (!_server.reusePort(_reuse_port) ||
        (_tcp_buffer_size > 0 && !_server.setSendBufferSize(_tcp_buffer_size)) ||
        !_server.bind(_server_address) ||
        !_server.listen(SERVER_BACKLOG))
    {
        _server.close();
        return false;
    }
    return true;
}


//----------------------------------------------------------------------------
// Stop and abort methods.
//----------------------------------------------------------------------------

bool ts::HTTPOutputPlugin::terminate(bool silent)
{
    if (_client.isConnected()) {
        _client.disconnect(silent);
    }
    if (_client.isOpen()) {
        _client.close(silent);
    }
    _server.close(silent);
    return true;
}

bool ts::HTTPOutputPlugin::abort()
{
    return terminate(true);
}

bool ts::HTTPOutputPlugin::stop()
{
    return terminate(false);
}


//----------------------------------------------------------------------------
// Send packets.
//----------------------------------------------------------------------------

bool ts::HTTPOutputPlugin::send(const TSPacket* buffer, const TSPacketMetadata* pkt_data, size_t packet_count)
{
    // Indicate that the plugin is stalled and all remaining packets should be dropped without being sent.
    bool drop_remaining_packets = false;

    // Loop over multiple clients if necessary.
    while (!tsp->aborting()) {

        // Establish one client connection, if none is connected.
        while (!_client.isConnected()) {

            // Declare the plugin as stalled while waiting for a client.
            if (!drop_remaining_packets) {
                drop_remaining_packets = tsp->startStalled();
            }

            // Wait for a new incoming client.
            IPSocketAddress client_address;
            debug(u"waiting for incoming client connection");
            if (!_server.accept(_client, client_address)) {
                // Error while accepting a client is fatal.
                return false;
            }
            verbose(u"client connected from %s", client_address);

            // Initialize the session, process request, send response headers.
            if (startSession()) {
                // Session initialized, we can start sending data.
                break;
            }

            // Session initialization error, close the connection.
            _client.disconnect(tsp->aborting());
            _client.close(tsp->aborting());
            if (!_multiple_clients) {
                return false;
            }
        }

        // If we were stalled, needs to return asap with success because packets were dropped.
        if (drop_remaining_packets) {
            return true;
        }

        // Send the TS packets to the client.
        if (_client.writeStream(buffer, packet_count * PKT_SIZE)) {
            return true;
        }

        // Send error, close the connection.
        _client.disconnect(tsp->aborting());
        _client.close(tsp->aborting());
        if (!_multiple_clients) {
            return false;
        }
    }
    return false;
}


//----------------------------------------------------------------------------
// Send a response header.
//----------------------------------------------------------------------------

bool ts::HTTPOutputPlugin::sendResponseHeader(const std::string& line)
{
    debug(u"response header: %s", line);
    std::string data(line);
    data += "\r\n";
    return _client.writeStream(data.data(), data.size());
}


//----------------------------------------------------------------------------
// Process request headers, send response headers.
//----------------------------------------------------------------------------

bool ts::HTTPOutputPlugin::startSession()
{
    UString request;
    UString header(1, SPACE); // Need an initial non-empty value
    ByteBlock data;
    data.reserve(1024);

    // Read request header lines, until an empty line is read.
    do {
        // Read a chunk of data.
        const size_t previous = data.size();
        size_t ret_size = 0;
        data.resize(previous + 512);
        if (!_client.readStream(data.data() + previous, data.size() - previous, ret_size, nullptr)) {
            return false; // receive error
        }
        data.resize(previous + ret_size);

        // Look for a header line.
        size_t eol = 0;
        while (!header.empty() && (eol = data.find('\n')) != NPOS) {
            // Extract the header line from the buffer.
            header.assignFromUTF8(reinterpret_cast<const char*>(data.data()), eol);
            header.trim();
            data.erase(0, eol + 1);
            debug(u"request header: %s", header);

            // The first header is the request.
            if (request.empty()) {
                request = header;
            }
        }

        // Filter long header lines, possibly infinite stream without EOL to crash the application.
        if (data.size() > _max_header_line_length) {
            error(u"HTTP header line too long: %d bytes", data.size());
            return false;
        }

    } while (!header.empty());

    // Expected request: "GET / HTTP/1.1"
    UStringVector fields;
    request.split(fields, ' ', true, true);
    const bool is_get = fields.size() >= 1 && fields[0] == u"GET";
    const UString& resource(fields.size() >= 2 ? fields[1] : UString::EMPTY());
    const UString& protocol(fields.size() >= 3 ? fields[2] : UString::EMPTY());
    const bool valid = is_get && resource == u"/" && protocol.starts_with(u"HTTP/");

    if (!valid && !_ignore_bad_request) {
        error(u"invalid client request: %s", request);
        sendResponseHeader(is_get ? "HTTP/1.1 404 Not Found" : "HTTP/1.1 400 Bad Request");
        sendResponseHeader("");
        return false;
    }
    else {
        // Send the HTTP response headers.
        sendResponseHeader("HTTP/1.1 200 OK");
        sendResponseHeader("Server: TSDuck/" TS_VERSION_STRING);
        sendResponseHeader("Content-Type: video/mp2t");
        sendResponseHeader("Connection: close");
        sendResponseHeader("");
        return true;
    }
}
