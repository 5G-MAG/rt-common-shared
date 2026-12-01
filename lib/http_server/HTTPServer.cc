/******************************************************************************
 * 5G-MAG Reference Tools: HTTPx Server: HTTP Server class
 ******************************************************************************
 * Copyright: (C)2026 British Broadcasting Corporation
 * Author(s): David Waring <david.waring2@bbc.co.uk>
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

#include <microhttpd.h>

#include <memory>
#include <mutex>

#include <fstream>
#include <sstream>
#include <stdexcept>

#include "common.hh"
#include "HTTPRequestHandler.hh"
#include "HTTPRequest.hh"
#include "HTTPResponse.hh"
#include "SockAddr.hh"
#include "version.h"

#include "HTTPServer.hh"

HTTPXPP_NAMESPACE_START

static MHD_Result _get_headers(void *cls, MHD_ValueKind kind, const char *key, const char *value);

HTTPServer::HTTPServer()
    :m_listenAddress()
    ,m_requestHandler(nullptr)
    ,m_mutex(new decltype(m_mutex)::element_type)
    ,m_mhd(nullptr)
    ,m_serverName()
{
}

HTTPServer::HTTPServer(const SockAddr &listen_address, const std::shared_ptr<HTTPRequestHandler> &request_handler)
    :m_listenAddress(listen_address)
    ,m_requestHandler(request_handler)
    ,m_mutex(new decltype(m_mutex)::element_type)
    ,m_mhd(nullptr)
    ,m_serverName()
{
    run();
}

HTTPServer::HTTPServer(const SockAddr &listen_address, const std::shared_ptr<HTTPRequestHandler> &request_handler,
                       const TlsConfig &tls)
    :m_listenAddress(listen_address)
    ,m_requestHandler(request_handler)
    ,m_mutex(new decltype(m_mutex)::element_type)
    ,m_mhd(nullptr)
    ,m_serverName()
    ,m_tls(tls)
{
    run();
}

HTTPServer::HTTPServer(HTTPServer &&other)
    :m_listenAddress(std::move(other.m_listenAddress))
    ,m_requestHandler(std::move(other.m_requestHandler))
    ,m_mutex(new decltype(m_mutex)::element_type)
    ,m_mhd(other.m_mhd)
    ,m_serverName(std::move(other.m_serverName))
    ,m_tls(std::move(other.m_tls))
    ,m_tlsCertificatePem(std::move(other.m_tlsCertificatePem))
    ,m_tlsPrivateKeyPem(std::move(other.m_tlsPrivateKeyPem))
{
    other.m_mhd = nullptr;
}

HTTPServer::~HTTPServer()
{
    if (m_requestHandler) {
        m_requestHandler->serverShutdown(*this);
    }
    close();
}

HTTPServer &HTTPServer::operator=(HTTPServer &&other)
{
    m_listenAddress = std::move(other.m_listenAddress);
    m_requestHandler = std::move(other.m_requestHandler);
    m_mhd = other.m_mhd;
    other.m_mhd = nullptr;
    m_tls = std::move(other.m_tls);
    m_tlsCertificatePem = std::move(other.m_tlsCertificatePem);
    m_tlsPrivateKeyPem = std::move(other.m_tlsPrivateKeyPem);

    return *this;
}

/* The whole text of a file, which has to exist and not be empty: the file of a TLS certificate or key. */
static std::string read_pem_file(const std::string &path, const char *what)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error(std::string("Cannot read the TLS ") + what + " file \"" + path + "\"");
    std::ostringstream text;
    text << in.rdbuf();
    if (text.str().empty()) throw std::runtime_error(std::string("The TLS ") + what + " file \"" + path + "\" is empty");
    return text.str();
}

void HTTPServer::run()
{
    std::lock_guard<decltype(m_mutex)::element_type> lock(*m_mutex);
    if (!m_mhd) {
        const unsigned int base_flags = MHD_USE_INTERNAL_POLLING_THREAD | MHD_USE_ERROR_LOG | (m_listenAddress.isIPv6()?MHD_USE_IPv6:0);
        if (m_tls) {
            if (MHD_is_feature_supported(MHD_FEATURE_TLS) != MHD_YES) {
                throw std::runtime_error("TLS was asked for, but libmicrohttpd was built without TLS support");
            }
            m_tlsCertificatePem = read_pem_file(m_tls->certificateFile, "certificate");
            m_tlsPrivateKeyPem = read_pem_file(m_tls->privateKeyFile, "private key");
            if (m_tls->privateKeyPassword) {
                m_mhd = MHD_start_daemon(base_flags | MHD_USE_TLS, 0, nullptr, nullptr, HTTPServer::__accessHandlerCallback, this,
                                         MHD_OPTION_SOCK_ADDR, static_cast<const struct sockaddr*>(m_listenAddress),
                                         MHD_OPTION_HTTPS_MEM_KEY, m_tlsPrivateKeyPem.c_str(),
                                         MHD_OPTION_HTTPS_MEM_CERT, m_tlsCertificatePem.c_str(),
                                         MHD_OPTION_HTTPS_KEY_PASSWORD, m_tls->privateKeyPassword->c_str(),
                                         MHD_OPTION_END);
            } else {
                m_mhd = MHD_start_daemon(base_flags | MHD_USE_TLS, 0, nullptr, nullptr, HTTPServer::__accessHandlerCallback, this,
                                         MHD_OPTION_SOCK_ADDR, static_cast<const struct sockaddr*>(m_listenAddress),
                                         MHD_OPTION_HTTPS_MEM_KEY, m_tlsPrivateKeyPem.c_str(),
                                         MHD_OPTION_HTTPS_MEM_CERT, m_tlsCertificatePem.c_str(),
                                         MHD_OPTION_END);
            }
            // Not a cleartext fallback: a certificate or key the TLS library refuses leaves no server.
            if (!m_mhd) throw std::runtime_error("Cannot start the HTTPS server: the TLS library refused the certificate or the key, or the address is in use");
        } else {
            m_mhd = MHD_start_daemon(base_flags, 0, nullptr, nullptr, HTTPServer::__accessHandlerCallback, this, MHD_OPTION_SOCK_ADDR, static_cast<const struct sockaddr*>(m_listenAddress), MHD_OPTION_END);
        }
        if (m_listenAddress.port() == 0) {
            /* TODO: Get ephemeral port from MHD */
        }
    }
}

void HTTPServer::close()
{
    std::lock_guard<decltype(m_mutex)::element_type> lock(*m_mutex);
    if (m_mhd) {
        MHD_stop_daemon(m_mhd);
        m_mhd = nullptr;
    }
}

const std::string &HTTPServer::httpLibraryVersion()
{
    static const std::string httpx_version_string{"5G-MAG-HTTP-Server/" HTTPXPP_SERVER_VERSION};
    return httpx_version_string;
}

const std::string &HTTPServer::httpLibraryVersionComment()
{
    static const std::string httpx_version_comment_string{std::format("microhttpd/{}", MHD_get_version())};
    return httpx_version_comment_string;
}

MHD_Result HTTPServer::__accessHandlerCallback(void *cls, struct MHD_Connection *connection, const char *url, const char *method,
                                        const char *version, const char *upload_data, size_t *upload_data_size, void **req_cls)
{
    HTTPServer *http_server = reinterpret_cast<HTTPServer*>(cls);

    std::map<std::string, std::list<std::string> > req_headers;
    MHD_get_connection_values(connection, MHD_HEADER_KIND, _get_headers, &req_headers);

    // Query arguments are fetched separately, with MHD_GET_ARGUMENT_KIND. The url parameter above is,
    // per microhttpd's MHD_AccessHandlerCallback documentation, "the URL of the connection request,
    // without the arguments", so a handler reading "?service-class=..." needs this call. _get_headers
    // is reused because its signature is generic over any MHD_ValueKind rather than header-specific.
    std::map<std::string, std::list<std::string> > req_query_args;
    MHD_get_connection_values(connection, MHD_GET_ARGUMENT_KIND, _get_headers, &req_query_args);

    HTTPRequest req(url, method, version, std::move(req_headers), std::move(req_query_args), std::vector<char>(upload_data, upload_data + *upload_data_size));

    auto response = http_server->m_requestHandler->doRequest(req, *http_server);
    struct MHD_Response *mhd_response = response.makeMHDResponse();
    MHD_Result ret = MHD_queue_response(connection, response.statusCode(), mhd_response);

    MHD_destroy_response(mhd_response);

    return ret;
}

static MHD_Result _get_headers(void *cls, MHD_ValueKind kind, const char *key, const char *value)
{
    auto &hdrs = *reinterpret_cast<std::map<std::string, std::list<std::string> >*>(cls);
    hdrs[key].emplace_back(value);
    return MHD_YES;
}

HTTPXPP_NAMESPACE_STOP

/* vim:ts=8:sts=4:sw=4:expandtab:
 */
