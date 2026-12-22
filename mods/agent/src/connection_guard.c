// connection_guard.c - the game connects only to the networks the agent was built with (see connection_guard.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "connection_guard.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>

#include <stdio.h>
#include <string.h>

/// Winsock's connect.
typedef int WSAAPI Connect(SOCKET socket, const struct sockaddr* address, int address_length);
/// Winsock's WSAConnect.
typedef int WSAAPI WsaConnect(SOCKET socket, const struct sockaddr* address, int address_length,
                              LPWSABUF caller_data, LPWSABUF callee_data, LPQOS socket_qos, LPQOS group_qos);
/// Winsock's WSAIoctl.
typedef int WSAAPI WsaIoctl(SOCKET socket, DWORD code, LPVOID in_buffer, DWORD in_size, LPVOID out_buffer,
                            DWORD out_size, LPDWORD returned, LPWSAOVERLAPPED overlapped,
                            LPWSAOVERLAPPED_COMPLETION_ROUTINE completion);
/// The ConnectEx a program gets from WSAIoctl (LPFN_CONNECTEX).
typedef BOOL PASCAL ConnectEx(SOCKET socket, const struct sockaddr* address, int address_length, PVOID send_buffer,
                              DWORD send_length, LPDWORD bytes_sent, LPOVERLAPPED overlapped);

// declared through the types, so the compiler checks that each detour matches the function it replaces
static Connect connect_detour;
static WsaConnect wsa_connect_detour;
static WsaIoctl wsa_ioctl_detour;
static ConnectEx connect_ex_detour;

static Connect* g_real_connect;
static WsaConnect* g_real_wsa_connect;
static WsaIoctl* g_real_wsa_ioctl;
static ConnectEx* g_real_connect_ex; // the one WSAIoctl first handed out, under g_lock

static const WSModApi* g_api;
static AgentNetwork g_networks[AGENT_MAX_NETWORKS];
static size_t g_network_count;

/// How many refused addresses are logged; later ones are only refused.
#define MAX_LOGGED 32
/// The longest text of an address and port, including the terminator.
#define MAX_ADDRESS_TEXT 64

// the refused addresses logged so far, and g_real_connect_ex, under g_lock (connections are opened on any thread)
static SRWLOCK g_lock = SRWLOCK_INIT;
static char g_logged[MAX_LOGGED][MAX_ADDRESS_TEXT];
static int g_logged_count;
static bool g_logged_full;

/// Turns a socket address into an address the networks can be checked against.
///
/// @param address  The socket address.
/// @param length   Its length, in bytes.
/// @param out      Receives the address.
/// @param port     Receives the port.
/// @return False if it is not a whole IPv4 or IPv6 socket address.
static bool read_address(const struct sockaddr* address, const int length, AgentAddress* out, unsigned* port) {
    memset(out, 0, sizeof *out);
    if (address->sa_family == AF_INET && length >= (int)sizeof(struct sockaddr_in)) {
        const struct sockaddr_in* ipv4 = (const struct sockaddr_in*)address;
        out->family = AGENT_IPV4;
        memcpy(out->bytes, &ipv4->sin_addr, 4);
        *port = ntohs(ipv4->sin_port);
        return true;
    }
    if (address->sa_family == AF_INET6 && length >= (int)sizeof(struct sockaddr_in6)) {
        const struct sockaddr_in6* ipv6 = (const struct sockaddr_in6*)address;
        out->family = AGENT_IPV6;
        memcpy(out->bytes, &ipv6->sin6_addr, 16);
        *port = ntohs(ipv6->sin6_port);
        return true;
    }
    return false;
}

/// Decides whether a connection may be opened. What is not an address at all (null, too short) is let through, for
/// the real function to fail on; a local (AF_UNIX) socket stays on the machine; an IPv4 or IPv6 address must be on
/// the networks; any other kind of network is refused.
///
/// @param address  The socket address the caller gave.
/// @param length   Its length, in bytes.
/// @return True if the connection may go ahead.
static bool allowed(const struct sockaddr* address, const int length) {
    if (!address || length < (int)sizeof address->sa_family) {
        return true;
    }
    if (address->sa_family == AF_UNIX) {
        return true;
    }
    if (address->sa_family != AF_INET && address->sa_family != AF_INET6) {
        return false;
    }
    AgentAddress checked;
    unsigned port = 0;
    if (!read_address(address, length, &checked, &port)) {
        return true; // too short to be an address: the real function refuses it
    }
    return agent_networks_contain(g_networks, g_network_count, &checked);
}

/// Logs a refused connection, once per address and port, up to MAX_LOGGED of them.
///
/// @param address   The socket address.
/// @param length    Its length, in bytes.
/// @param function  The function that was called, for the log.
static void note_refused(const struct sockaddr* address, const int length, const char* function) {
    char text[MAX_ADDRESS_TEXT];
    AgentAddress checked;
    unsigned port = 0;
    char host[INET6_ADDRSTRLEN] = "?";
    if (read_address(address, length, &checked, &port)) {
        const void* bytes = address->sa_family == AF_INET
                ? (const void*)&((const struct sockaddr_in*)address)->sin_addr
                : (const void*)&((const struct sockaddr_in6*)address)->sin6_addr;
        InetNtopA(address->sa_family, bytes, host, sizeof host);
        snprintf(text, sizeof text, "%s port %u", host, port);
    }
    else {
        snprintf(text, sizeof text, "an address of family %d", address->sa_family);
    }

    AcquireSRWLockExclusive(&g_lock);
    bool seen = false;
    for (int i = 0; i < g_logged_count && !seen; i++) {
        seen = strcmp(g_logged[i], text) == 0;
    }
    const bool log_it = !seen && g_logged_count < MAX_LOGGED;
    const bool now_full = !seen && !log_it && !g_logged_full;
    if (log_it) {
        snprintf(g_logged[g_logged_count++], MAX_ADDRESS_TEXT, "%s", text);
    }
    if (now_full) {
        g_logged_full = true;
    }
    ReleaseSRWLockExclusive(&g_lock);

    if (log_it) {
        g_api->log("agent: guard: refused a connection to %s (%s; not on an allowed network)", text, function);
    }
    else if (now_full) {
        g_api->log("agent: guard: more than %d addresses refused; the rest are not logged", MAX_LOGGED);
    }
}

/// Replaces connect: refuses an address off the networks, as an unreachable network, and passes the rest on.
///
/// @param socket          The socket.
/// @param address         Where to connect.
/// @param address_length  The address's length, in bytes.
/// @return What connect returns, or SOCKET_ERROR (with WSAENETUNREACH) when refused.
static int WSAAPI connect_detour(const SOCKET socket, const struct sockaddr* address, const int address_length) {
    if (!allowed(address, address_length)) {
        note_refused(address, address_length, "connect");
        WSASetLastError(WSAENETUNREACH);
        return SOCKET_ERROR;
    }
    return g_real_connect(socket, address, address_length);
}

/// Replaces WSAConnect: refuses an address off the networks, as an unreachable network, and passes the rest on.
///
/// @param socket          The socket.
/// @param address         Where to connect.
/// @param address_length  The address's length, in bytes.
/// @param caller_data     Data to send while connecting.
/// @param callee_data     Receives data sent back while connecting.
/// @param socket_qos      The socket's flow specs.
/// @param group_qos       Reserved.
/// @return What WSAConnect returns, or SOCKET_ERROR (with WSAENETUNREACH) when refused.
static int WSAAPI wsa_connect_detour(const SOCKET socket, const struct sockaddr* address, const int address_length,
                                     const LPWSABUF caller_data, const LPWSABUF callee_data, const LPQOS socket_qos,
                                     const LPQOS group_qos) {
    if (!allowed(address, address_length)) {
        note_refused(address, address_length, "WSAConnect");
        WSASetLastError(WSAENETUNREACH);
        return SOCKET_ERROR;
    }
    return g_real_wsa_connect(socket, address, address_length, caller_data, callee_data, socket_qos, group_qos);
}

/// Stands in for ConnectEx: refuses an address off the networks, as an unreachable network, and passes the rest on
/// to the ConnectEx WSAIoctl gave.
///
/// @param socket          The socket (bound already, as ConnectEx needs).
/// @param address         Where to connect.
/// @param address_length  The address's length, in bytes.
/// @param send_buffer     Data to send once connected, or nullptr.
/// @param send_length     Its length, in bytes.
/// @param bytes_sent      Receives how much was sent.
/// @param overlapped      The overlapped operation.
/// @return What ConnectEx returns, or FALSE (with WSAENETUNREACH) when refused.
static BOOL PASCAL connect_ex_detour(const SOCKET socket, const struct sockaddr* address, const int address_length,
                                     const PVOID send_buffer, const DWORD send_length, const LPDWORD bytes_sent,
                                     const LPOVERLAPPED overlapped) {
    if (!allowed(address, address_length)) {
        note_refused(address, address_length, "ConnectEx");
        WSASetLastError(WSAENETUNREACH);
        return FALSE;
    }
    return g_real_connect_ex(socket, address, address_length, send_buffer, send_length, bytes_sent, overlapped);
}

/// Replaces WSAIoctl: passes every request on, and when one asks for ConnectEx, hands out connect_ex_detour in its
/// place. Should a later request give a different ConnectEx (another provider's), one stand-in cannot guard both, so
/// that request fails instead of handing out an unguarded one.
///
/// @param socket      The socket.
/// @param code        The request.
/// @param in_buffer   Its input (for ConnectEx, the GUID asked for).
/// @param in_size     The input's size, in bytes.
/// @param out_buffer  Receives its output (for ConnectEx, the function's address).
/// @param out_size    The output's size, in bytes.
/// @param returned    Receives how many bytes were written.
/// @param overlapped  The overlapped operation, or nullptr.
/// @param completion  The completion routine, or nullptr.
/// @return What WSAIoctl returns, or SOCKET_ERROR (with WSAEOPNOTSUPP) for a second, different ConnectEx.
static int WSAAPI wsa_ioctl_detour(const SOCKET socket, const DWORD code, const LPVOID in_buffer, const DWORD in_size,
                                   const LPVOID out_buffer, const DWORD out_size, const LPDWORD returned,
                                   const LPWSAOVERLAPPED overlapped,
                                   const LPWSAOVERLAPPED_COMPLETION_ROUTINE completion) {
    const int status = g_real_wsa_ioctl(socket, code, in_buffer, in_size, out_buffer, out_size, returned, overlapped,
                                        completion);
    const GUID connect_ex_id = WSAID_CONNECTEX;
    const bool asks_for_connect_ex = status == 0 && code == SIO_GET_EXTENSION_FUNCTION_POINTER && in_buffer &&
            in_size >= sizeof connect_ex_id && out_buffer && out_size >= sizeof(ConnectEx*) &&
            memcmp(in_buffer, &connect_ex_id, sizeof connect_ex_id) == 0;
    if (!asks_for_connect_ex) {
        return status;
    }

    ConnectEx* given = nullptr;
    memcpy(&given, out_buffer, sizeof given);
    AcquireSRWLockExclusive(&g_lock);
    if (!g_real_connect_ex) {
        g_real_connect_ex = given;
    }
    const bool guarded = g_real_connect_ex == given;
    ReleaseSRWLockExclusive(&g_lock);

    if (!guarded) {
        g_api->log("agent: guard: WSAIoctl gave a second, different ConnectEx; refused, as it cannot be guarded");
        WSASetLastError(WSAEOPNOTSUPP);
        return SOCKET_ERROR;
    }
    ConnectEx* stand_in = connect_ex_detour;
    memcpy(out_buffer, &stand_in, sizeof stand_in);
    return status;
}

/// Keeps the networks, then replaces connect, WSAConnect and WSAIoctl.
bool agent_connection_guard_install(const WSModApi* api, const AgentNetwork* networks, const size_t count) {
    if (count > (size_t)AGENT_MAX_NETWORKS) {
        return false;
    }
    g_api = api;
    memcpy(g_networks, networks, count * sizeof networks[0]);
    g_network_count = count;
    return api->hook_install_api(L"ws2_32.dll", "connect", (void*)connect_detour, (void**)&g_real_connect) &&
           api->hook_install_api(L"ws2_32.dll", "WSAConnect", (void*)wsa_connect_detour,
                                 (void**)&g_real_wsa_connect) &&
           api->hook_install_api(L"ws2_32.dll", "WSAIoctl", (void*)wsa_ioctl_detour, (void**)&g_real_wsa_ioctl);
}
