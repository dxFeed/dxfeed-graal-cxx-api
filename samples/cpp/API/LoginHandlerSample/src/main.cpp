// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include <dxfeed_graal_cpp_api/api.hpp>

#include <atomic>
#include <chrono>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace dxfcpp;
using namespace std::literals;

void printUsage() {
    const auto usageString = R"(
Usage:
LoginHandlerSample [<address> <user> <password> [<symbol>]] [--duration <seconds>]

Where:
    address  - The address of a server that asks for a login, e.g. "host:port" or "dxlink:wss://host/path".
               Without it the sample starts a local publisher with the user "sample-user" and the password
               "sample-password" on 127.0.0.1:17665 and publishes quotes of the symbol to it.
    user     - The user of the server: the sample "fetches" a basic token of the user and the password.
    password - The password of the user.
    symbol   - The symbol of the quotes (default: "ETH/USD:GDAX").
    duration - Run for the given number of seconds and exit: the exit code is 0 if a quote was received, 1 otherwise.
               Without it the sample runs until enter is pressed.

Examples:
    LoginHandlerSample
    LoginHandlerSample demo.dxfeed.com:7300 demo demo --duration 30
)";

    std::cout << usageString << std::endl;
}

std::string timestamp() {
    return TimeFormat::DEFAULT_WITH_MILLIS.format(now());
}

void print(const std::string &line) {
    std::cout << timestamp() + " " + line + "\n" << std::flush;
}

// A thread that is stopped and joined on every way out of a scope, also on an exception.
class StoppableThread {
    std::atomic<bool> stopped_{};
    std::thread thread_{};

    public:
    template <typename Function> void start(Function function) {
        thread_ = std::thread(std::move(function), std::cref(stopped_));
    }

    void stop() {
        stopped_ = true;

        if (thread_.joinable()) {
            thread_.join();
        }
    }

    ~StoppableThread() {
        stop();
    }
};

// Demonstrates how to connect through a login handler: the handler gives the server the token of the connection,
// fetched on another thread when the server asks for a login, and the token is renewed every 10 seconds without a
// restart. The sample never prints a token.
int main(int argc, char *argv[]) {
    try {
        std::string address{};
        std::string user = "sample-user";
        std::string password = "sample-password";
        std::string symbol = "ETH/USD:GDAX";
        std::optional<std::chrono::duration<double>> duration{};
        std::vector<std::string> positional{};

        for (int i = 1; i < argc; i++) {
            const std::string arg = argv[i];

            if (arg == "-h" || arg == "--help") {
                printUsage();

                return 0;
            }

            if (arg == "--duration") {
                if (i + 1 == argc) {
                    std::cerr << "No value of --duration\n";
                    printUsage();

                    return 1;
                }

                duration = std::chrono::duration<double>(std::stod(argv[++i]));
            } else {
                positional.push_back(arg);
            }
        }

        if (positional.size() == 1 || positional.size() == 2 || positional.size() > 4) {
            std::cerr << "An address needs a user and a password\n";
            printUsage();

            return 1;
        }

        if (!positional.empty()) {
            address = positional[0];
            user = positional[1];
            password = positional[2];

            if (positional.size() == 4) {
                symbol = positional[3];
            }
        }

        // Disable QD logging.
        // Logging::init();

        // Without an address: a local publisher that asks for the user and the password, and publishes quotes.
        std::shared_ptr<DXEndpoint> publisher{};
        // Declared after the publisher: stopped before it is released.
        StoppableThread publishing{};

        if (address.empty()) {
            publisher = DXEndpoint::create(DXEndpoint::Role::PUBLISHER);
            publisher->connect(":17665[bindAddr=127.0.0.1,auth=" + user + ":" + password + "]");
            address = "127.0.0.1:17665";

            publishing.start([publisher, symbol](const std::atomic<bool> &stopped) {
                for (double price = 100.0; !stopped; price += 0.01) {
                    auto quote = std::make_shared<Quote>(symbol);

                    quote->setBidPrice(price);
                    quote->setAskPrice(price + 0.1);
                    publisher->getPublisher()->publishEvents(quote);
                    std::this_thread::sleep_for(500ms);
                }
            });
        }

        // The token service of the application: a real one makes an HTTP request, which takes time.
        auto fetchToken = [user, password] {
            std::this_thread::sleep_for(100ms);

            return AuthToken::createBasicToken(user, password);
        };

        // The function is called on the thread that reads the connection, which must not block: the token is fetched
        // on another thread, which then answers the request.
        auto handler =
            LoginHandler::create([fetchToken](const std::shared_ptr<LoginRequest> &request, const std::string &reason) {
                print("Login request: " + reason);

                std::thread([request, fetchToken] {
                    try {
                        if (request->complete(fetchToken())) {
                            print("Login request answered with a new token");
                        }
                    } catch (const std::exception &e) {
                        // The request has no answer: the last pointer to it fails it (or call request->fail() with a
                        // message for the server).
                        print("No token: "s + e.what());
                    }
                }).detach();
            });

        auto endpoint = DXEndpoint::create(DXEndpoint::Role::FEED);
        auto received = std::make_shared<std::atomic<bool>>(false);

        endpoint->addStateChangeListener([](DXEndpoint::State oldState, DXEndpoint::State newState) {
            print("Endpoint state: " + DXEndpoint::stateToString(oldState) + " -> " +
                  DXEndpoint::stateToString(newState));
        });

        // The address selects the handler by its name: host:port[login=callback:<name>].
        endpoint->connect(handler->address(address));

        auto subscription = endpoint->getFeed()->createSubscription(Quote::TYPE);

        subscription->addEventListener<Quote>([received](const auto &quotes) {
            *received = true;

            for (const auto &quote : quotes) {
                print(quote->toString());
            }
        });
        subscription->addSymbols(symbol);

        // Renew the token every 10 seconds, before it expires: the next login of a server sends the new token without
        // calling the function. The connection that is already authorized keeps working; endpoint->reconnect() would
        // make it log in with the new token at once.
        // Timer::stop() does not wait for a renewal in progress, so the task holds what it uses by value; a weak
        // pointer does not keep the handler alive.
        auto renewTimer = Timer::schedule(
            [weakHandler = std::weak_ptr<LoginHandler>(handler), fetchToken] {
                if (const auto alive = weakHandler.lock()) {
                    alive->setToken(fetchToken());
                    print("Token renewed");
                }
            },
            10s, 10s);

        if (duration) {
            std::this_thread::sleep_for(*duration);
        } else {
            std::cin.get();
        }

        renewTimer->stop();
        endpoint->closeAndAwaitTermination();

        // Close the endpoint first, then destroy the handler.
        handler.reset();

        publishing.stop();

        if (publisher) {
            publisher->closeAndAwaitTermination();
        }

        if (duration) {
            return *received ? 0 : 1;
        }
    } catch (const RuntimeException &e) {
        std::cerr << e << '\n';

        return 1;
    } catch (const std::exception &e) {
        // For example, std::stod of an invalid number.
        std::cerr << e.what() << '\n';

        return 1;
    }

    return 0;
}
