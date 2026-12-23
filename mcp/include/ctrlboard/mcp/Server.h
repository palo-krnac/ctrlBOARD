#pragma once

#include <iosfwd>
#include <memory>
#include <string>

namespace ctrlboard::mcp {

struct Session;

// Model Context Protocol server for one ctrlBOARD session.
//
// It speaks JSON-RPC 2.0 and exposes the board as tools, so an AI agent can
// place parts, connect nets, run the autorouter, read the design rule check
// and look at a picture of the result. Every edit can be undone. The server
// has no dependency on Qt and runs headless (see ctrlboard-cli) or, later,
// attached to the running application.
class Server {
public:
    // A server with a session of its own.
    Server();
    // A server working on a session someone else owns, such as the open
    // window of the application. The session must outlive the server.
    explicit Server(Session& session);
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    // Handles one JSON-RPC message, or several in an array. Returns the response as one line of
    // JSON, or an empty string when there were only notifications. Never throws. `unreadable`, if given,
    // is set when the text is no JSON at all.
    std::string handleMessage(const std::string& message, bool* unreadable = nullptr);

    // stdio transport: one JSON message per line, until end of input.
    void run(std::istream& in, std::ostream& out);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

}  // namespace ctrlboard::mcp
