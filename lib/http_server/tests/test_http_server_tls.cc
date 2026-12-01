/******************************************************************************
 * 5G-MAG Reference Tools: HTTPx Server: HTTPServer TLS unit test
 ******************************************************************************
 * Copyright: (C)2026 5G-MAG Association
 * License: 5G-MAG Public License v1
 *
 * Licensed under the License terms and conditions for use, reproduction, and
 * distribution of 5G-MAG software (the “License”).  You may not use this file
 * except in compliance with the License.  You may obtain a copy of the License at
 * https://www.5g-mag.com/reference-tools.  Unless required by applicable law or
 * agreed to in writing, software distributed under the License is distributed on
 * an “AS IS” BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express
 * or implied.
 *
 * See the License for the specific language governing permissions and limitations
 * under the License.
 */

/* Covers HTTPServer's TLS support: the server of the reference points that TS 26.517 V19.3.0 clause 8.2.1.1 holds to
 * "TLS [24] shall be supported on these interfaces".
 *
 * A real client, GnuTLS, connects over a socket to a server started with a certificate and a key, verifies the
 * certificate against a trust anchor it is given, and asks for a page. The cases:
 *   - a client that trusts the certificate gets the page, over TLS 1.3 [24];
 *   - a client that does not trust it, and one that expects another host name, are refused at the handshake;
 *   - cleartext HTTP sent to the TLS port gets no HTTP response;
 *   - a server asked for TLS never falls back to cleartext: a missing, empty or mismatched certificate or key stops
 *     it with an exception;
 *   - a server not asked for TLS is unchanged.
 *
 * The certificate and the keys below exist for this test alone: a self-signed ECDSA P-256 certificate for
 * localhost and 127.0.0.1, valid for 100 years, its key, and an unrelated key. */

#include <gnutls/gnutls.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>

#include "common.hh"
#include "HTTPRequest.hh"
#include "HTTPRequestHandler.hh"
#include "HTTPResponse.hh"
#include "HTTPServer.hh"
#include "SockAddr.hh"

HTTPXPP_NAMESPACE_USING(HTTPServer);
HTTPXPP_NAMESPACE_USING(HTTPRequest);
HTTPXPP_NAMESPACE_USING(HTTPRequestHandler);
HTTPXPP_NAMESPACE_USING(HTTPResponse);
HTTPXPP_NAMESPACE_USING(SockAddr);

static const char *const TEST_CERTIFICATE_PEM =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIBmzCCAUGgAwIBAgIUTjzASTTMsKtMb0seL8Dv3i2aoVIwCgYIKoZIzj0EAwIw\n"
    "FDESMBAGA1UEAwwJbG9jYWxob3N0MCAXDTI2MTIwMTExNTYzM1oYDzIxMjYxMTA3\n"
    "MTE1NjMzWjAUMRIwEAYDVQQDDAlsb2NhbGhvc3QwWTATBgcqhkjOPQIBBggqhkjO\n"
    "PQMBBwNCAAT/faLxKfNOdtRVzZuZZVkKF+zQZdsZwE8Lt40Z34tRLYKwiEzmMpff\n"
    "zdpxKTJrvAbSa2D+GcF2/Tyc1lGzNFrho28wbTAdBgNVHQ4EFgQU3xhGhFUR1kQu\n"
    "dRMdBUiVn8H4CQUwHwYDVR0jBBgwFoAU3xhGhFUR1kQudRMdBUiVn8H4CQUwDwYD\n"
    "VR0TAQH/BAUwAwEB/zAaBgNVHREEEzARgglsb2NhbGhvc3SHBH8AAAEwCgYIKoZI\n"
    "zj0EAwIDSAAwRQIhAOXVZWsS8qxh4hNnZMdku9NRn/JEWBJVwKGFF1Di/e+YAiAf\n"
    "zIvrAmHRlNEDEZPEBrbOfQLbBS7b9QyXrpL8hRK30g==\n"
    "-----END CERTIFICATE-----\n";

static const char *const TEST_KEY_PEM =
    "-----BEGIN PRIVATE KEY-----\n"
    "MIGHAgEAMBMGByqGSM49AgEGCCqGSM49AwEHBG0wawIBAQQgoxGcNlknf0ltsxwe\n"
    "D7iauyu5HiwxE9Azm8VILBjDJ1ehRANCAAT/faLxKfNOdtRVzZuZZVkKF+zQZdsZ\n"
    "wE8Lt40Z34tRLYKwiEzmMpffzdpxKTJrvAbSa2D+GcF2/Tyc1lGzNFrh\n"
    "-----END PRIVATE KEY-----\n";

static const char *const UNRELATED_KEY_PEM =
    "-----BEGIN EC PRIVATE KEY-----\n"
    "MHcCAQEEIEkjUjqTVK9BzjZp1vSFBd6MzpnCMtKEQvdnBMERCE5ToAoGCCqGSM49\n"
    "AwEHoUQDQgAErh55nSa8BYQnisS65A/ac7teItpUUojb+GEMLHoDlblJicIJPYyn\n"
    "8UOSPtmlUILdcwygGvgrSJwD1ac7KDs7eg==\n"
    "-----END EC PRIVATE KEY-----\n";

static size_t total = 0, failed = 0;

#define CHECK(cond, msg) do { \
    total++; \
    if (!(cond)) { failed++; std::fprintf(stderr, "FAILED: %s\n", msg); } \
    else { std::fprintf(stderr, "OK: %s\n", msg); } \
} while (0)

namespace {

class HelloHandler : public HTTPRequestHandler {
public:
    HTTPResponse doRequest(const HTTPRequest &request, const HTTPServer &server) override
    {
        const std::string text("tls ok");
        HTTPResponse response(std::vector<char>(text.begin(), text.end()));
        response.statusCode(200);
        return response;
    }
};

std::string write_file(const std::string &dir, const std::string &name, const std::string &text)
{
    const std::string path = dir + "/" + name;
    std::ofstream out(path, std::ios::binary);
    out << text;
    return path;
}

int connect_to(unsigned short port)
{
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return -1;
    }
    struct timeval tv{5, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    return fd;
}

struct TlsResult {
    bool handshake_ok = false;
    std::string handshake_error;
    gnutls_protocol_t version = GNUTLS_VERSION_UNKNOWN;
    std::string response;
};

/* Connect with TLS, trusting the given PEM certificate (none when empty), expecting the given host name. */
TlsResult https_get(unsigned short port, const std::string &trusted_pem, const std::string &expected_host)
{
    TlsResult result;
    int fd = connect_to(port);
    if (fd < 0) { result.handshake_error = "connect failed"; return result; }

    gnutls_certificate_credentials_t cred;
    gnutls_certificate_allocate_credentials(&cred);
    if (!trusted_pem.empty()) {
        gnutls_datum_t pem{reinterpret_cast<unsigned char*>(const_cast<char*>(trusted_pem.data())),
                           static_cast<unsigned int>(trusted_pem.size())};
        gnutls_certificate_set_x509_trust_mem(cred, &pem, GNUTLS_X509_FMT_PEM);
    }
    gnutls_session_t session;
    gnutls_init(&session, GNUTLS_CLIENT);
    gnutls_set_default_priority(session);
    gnutls_credentials_set(session, GNUTLS_CRD_CERTIFICATE, cred);
    gnutls_session_set_verify_cert(session, expected_host.c_str(), 0);
    gnutls_transport_set_int(session, fd);

    int rc;
    do { rc = gnutls_handshake(session); } while (rc < 0 && gnutls_error_is_fatal(rc) == 0);
    if (rc >= 0) {
        result.handshake_ok = true;
        result.version = gnutls_protocol_get_version(session);
        const std::string request = "GET /x HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
        gnutls_record_send(session, request.data(), request.size());
        char buffer[2048];
        ssize_t n;
        while ((n = gnutls_record_recv(session, buffer, sizeof(buffer))) > 0) result.response.append(buffer, n);
        gnutls_bye(session, GNUTLS_SHUT_RDWR);
    } else {
        result.handshake_error = gnutls_strerror(rc);
    }
    gnutls_deinit(session);
    gnutls_certificate_free_credentials(cred);
    ::close(fd);
    return result;
}

/* Cleartext HTTP to whatever listens on the port. */
std::string plain_get(unsigned short port)
{
    int fd = connect_to(port);
    if (fd < 0) return std::string();
    const std::string request = "GET /x HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
    ::send(fd, request.data(), request.size(), MSG_NOSIGNAL);
    std::string response;
    char buffer[2048];
    ssize_t n;
    while ((n = ::recv(fd, buffer, sizeof(buffer), 0)) > 0) response.append(buffer, n);
    ::close(fd);
    return response;
}

std::unique_ptr<HTTPServer> start_tls(const std::shared_ptr<HTTPRequestHandler> &handler, const HTTPServer::TlsConfig &tls,
                                      unsigned short &port)
{
    for (unsigned short candidate = 23000 + static_cast<unsigned short>(::getpid() % 2000); candidate < 25000; candidate++) {
        try {
            auto server = std::make_unique<HTTPServer>(SockAddr(AF_INET, "127.0.0.1", candidate), handler, tls);
            port = candidate;
            return server;
        } catch (const std::runtime_error &) {
            // the address may be in use: try the next one
        }
    }
    return nullptr;
}

} // namespace

int main()
{
    char dir_template[] = "/tmp/httpxpp-tls-XXXXXX";
    const std::string dir(mkdtemp(dir_template));
    const std::string cert = write_file(dir, "cert.pem", TEST_CERTIFICATE_PEM);
    const std::string key = write_file(dir, "key.pem", TEST_KEY_PEM);
    const std::string other_key = write_file(dir, "other-key.pem", UNRELATED_KEY_PEM);
    const std::string empty = write_file(dir, "empty.pem", "");
    const std::string trusted(TEST_CERTIFICATE_PEM);

    auto handler = std::make_shared<HelloHandler>();
    unsigned short port = 0;
    HTTPServer::TlsConfig tls{cert, key, std::nullopt};

    {
        auto server = start_tls(handler, tls, port);
        CHECK(server != nullptr, "a server starts with a certificate and a key");
        if (server) {
            CHECK(server->tlsEnabled(), "the server reports that TLS is enabled");

            auto good = https_get(port, trusted, "localhost");
            CHECK(good.handshake_ok, "a client that trusts the certificate completes the handshake");
            CHECK(good.version == GNUTLS_TLS1_3, "the connection is TLS 1.3");
            CHECK(good.response.find("HTTP/1.1 200") == 0, "the page is served: status 200");
            CHECK(good.response.find("tls ok") != std::string::npos, "the page is served: body");

            auto by_address = https_get(port, trusted, "127.0.0.1");
            CHECK(by_address.handshake_ok, "the certificate also names 127.0.0.1");

            auto untrusting = https_get(port, std::string(), "localhost");
            CHECK(!untrusting.handshake_ok, "a client that does not trust the certificate is refused at the handshake");

            auto wrong_host = https_get(port, trusted, "other.invalid");
            CHECK(!wrong_host.handshake_ok, "a client expecting another host name is refused at the handshake");

            auto cleartext = plain_get(port);
            CHECK(cleartext.find("HTTP/1.1 200") == std::string::npos && cleartext.find("tls ok") == std::string::npos,
                  "cleartext HTTP sent to the TLS port gets no page");

            // The server keeps serving after the refused connections.
            auto again = https_get(port, trusted, "localhost");
            CHECK(again.handshake_ok && again.response.find("tls ok") != std::string::npos,
                  "the server still serves after refused connections");
        }
    }

    auto throws = [&](const HTTPServer::TlsConfig &config) {
        try {
            HTTPServer server(SockAddr(AF_INET, "127.0.0.1", 25100), handler, config);
        } catch (const std::runtime_error &) {
            return true;
        }
        return false;
    };
    CHECK(throws({dir + "/absent.pem", key, std::nullopt}), "a missing certificate file stops the server");
    CHECK(throws({cert, dir + "/absent.pem", std::nullopt}), "a missing key file stops the server");
    CHECK(throws({empty, key, std::nullopt}), "an empty certificate file stops the server");
    CHECK(throws({cert, empty, std::nullopt}), "an empty key file stops the server");
    CHECK(throws({cert, other_key, std::nullopt}), "a key that is not the certificate's stops the server");

    {
        // A server not asked for TLS is as it was.
        unsigned short plain_port = 0;
        std::unique_ptr<HTTPServer> plain;
        for (unsigned short candidate = 25200; candidate < 25400 && !plain; candidate++) {
            auto s = std::make_unique<HTTPServer>(SockAddr(AF_INET, "127.0.0.1", candidate), handler);
            if (plain_get(candidate).find("HTTP/1.1 200") != std::string::npos) { plain = std::move(s); plain_port = candidate; }
        }
        CHECK(plain != nullptr, "a server not asked for TLS answers cleartext HTTP");
        if (plain) {
            CHECK(!plain->tlsEnabled(), "and reports that TLS is not enabled");
            auto refused = https_get(plain_port, trusted, "localhost");
            CHECK(!refused.handshake_ok, "and is not a TLS server");
        }
    }

    for (const auto &name : {"cert.pem", "key.pem", "other-key.pem", "empty.pem"}) ::unlink((dir + "/" + name).c_str());
    ::rmdir(dir.c_str());

    std::fprintf(stderr, "Test: HTTPServer TLS Pass: %zu Fail: %zu\n", total - failed, failed);
    return failed == 0 ? 0 : 1;
}

/* vim:ts=8:sts=4:sw=4:expandtab:
 */
