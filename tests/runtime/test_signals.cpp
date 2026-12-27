// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/signal_dispatcher.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace
{

int gFailures = 0;

void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++gFailures;
    }
}

void testBasicConnectEmitDisconnect()
{
    kaira::runtime::SignalDispatcher dispatcher;
    int callsA = 0;
    int callsB = 0;
    std::string lastText;

    const auto idA = dispatcher.connect(1, "ping", [&](std::span<const kaira::runtime::SignalArg> args) {
        ++callsA;
        if (!args.empty()) {
            if (const auto *s = std::get_if<std::string>(&args[0])) {
                lastText = *s;
            }
        }
    });
    const auto idB = dispatcher.connect(1, "ping", [&](std::span<const kaira::runtime::SignalArg>) {
        ++callsB;
    });

    check(idA != kaira::runtime::kInvalidSignalConnectionId, "connect returns valid id A");
    check(idB != kaira::runtime::kInvalidSignalConnectionId, "connect returns valid id B");
    check(dispatcher.connectionCount() == 2, "connection count is 2");

    const kaira::runtime::SignalArg msg = std::string("hello");
    dispatcher.emitSignal(1, "ping", std::span<const kaira::runtime::SignalArg>(&msg, 1));
    check(callsA == 1 && callsB == 1, "both listeners invoked");
    check(lastText == "hello", "string arg delivered");

    check(dispatcher.disconnect(idA), "disconnect idA succeeded");
    check(!dispatcher.disconnect(idA), "disconnect idA twice returns false");
    check(dispatcher.connectionCount() == 1, "connection count is 1");

    dispatcher.emitSignal(1, "ping");
    check(callsA == 1 && callsB == 2, "only remaining listener invoked");
}

void testReentrancyAndCleanup()
{
    kaira::runtime::SignalDispatcher dispatcher;
    int selfCalls = 0;
    int cleanupCalls = 0;
    kaira::runtime::SignalConnectionId selfId = kaira::runtime::kInvalidSignalConnectionId;

    selfId = dispatcher.connect(
        10,
        "once",
        [&](std::span<const kaira::runtime::SignalArg>) {
            ++selfCalls;
            dispatcher.disconnect(selfId);
        },
        20,
        [&](kaira::runtime::SignalConnectionId) {
            ++cleanupCalls;
        });

    int otherCalls = 0;
    dispatcher.connect(10, "once", [&](std::span<const kaira::runtime::SignalArg>) {
        ++otherCalls;
    });

    dispatcher.emitSignal(10, "once");
    dispatcher.emitSignal(10, "once");
    check(selfCalls == 1, "self-disconnecting listener called once");
    check(otherCalls == 2, "sibling listener unaffected by mid-emit disconnect");
    check(cleanupCalls == 1, "cleanup hook invoked once");

    // listener-side entity disconnect
    int entityCleanup = 0;
    dispatcher.connect(
        10,
        "other",
        [](std::span<const kaira::runtime::SignalArg>) { },
        99,
        [&](kaira::runtime::SignalConnectionId) {
            ++entityCleanup;
        });
    dispatcher.disconnectAllForEntity(99);
    check(entityCleanup == 1, "disconnectAllForEntity removes listener connections");
    check(dispatcher.connectionCount() == 1, "only unrelated connection remains");

    dispatcher.clear();
    check(dispatcher.connectionCount() == 0, "clear removes all connections");
}

void testRecursionGuard()
{
    kaira::runtime::SignalDispatcher dispatcher;
    std::vector<std::string> errors;
    dispatcher.setErrorCallback([&](const std::string &msg) {
        errors.push_back(msg);
    });

    dispatcher.connect(5, "loop", [&](std::span<const kaira::runtime::SignalArg>) {
        dispatcher.emitSignal(5, "loop");
    });

    dispatcher.emitSignal(5, "loop");
    check(!errors.empty(), "recursion guard reported error");
}

} // namespace

int main()
{
    testBasicConnectEmitDisconnect();
    testReentrancyAndCleanup();
    testRecursionGuard();
    return gFailures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
