/****************************************************************************
 *  Genesis Plus DC - Sega Channel Network Client (KallistiOS)
 *
 *  Connects to the Sega Channel backend server over the Dreamcast
 *  Broadband Adapter (BBA) using KallistiOS's BSD socket API.
 *
 *  Ported from the cross-platform sc_net.c (Genesis Plus GX fork).
 *  - Removed Winsock paths
 *  - Uses KOS net_init() for BBA initialization
 *  - Uses inet_addr() instead of getaddrinfo() for simplicity
 *
 ****************************************************************************************/

#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef _arch_dreamcast
  #include <kos/net.h>
  #include <sys/socket.h>
  #include <netinet/in.h>
  #include <netinet/tcp.h>
  #include <arpa/inet.h>
  #include <unistd.h>
#else
  /* Fallback for non-DC builds (testing on PC) */
  #include <sys/socket.h>
  #include <netinet/in.h>
  #include <netinet/tcp.h>
  #include <arpa/inet.h>
  #include <unistd.h>
#endif

#include "types.h"
#include "sc_net.h"

/* Global state */
sc_net_t sc_net;

/* Internal helpers */
static int sc_recv_exact(uint8 *buf, uint32 size);
static int sc_send_all(const uint8 *buf, uint32 size);

void sc_net_init(const char *host, int port)
{
  memset(&sc_net, 0, sizeof(sc_net));
  sc_net.socket_fd = -1;
  sc_net.connected = 0;

  if (host)
    strncpy(sc_net.host, host, sizeof(sc_net.host) - 1);
  else
    strncpy(sc_net.host, "127.0.0.1", sizeof(sc_net.host) - 1);

  sc_net.port = (port > 0) ? port : SC_DEFAULT_PORT;
}

void sc_net_shutdown(void)
{
  if (sc_net.socket_fd >= 0)
  {
    close(sc_net.socket_fd);
    sc_net.socket_fd = -1;
  }
  sc_net.connected = 0;
}

int sc_net_connect(void)
{
  struct sockaddr_in addr;
  int sock;
  int flag;

  if (sc_net.connected)
    return 1;

  /* Close any stale socket */
  if (sc_net.socket_fd >= 0)
  {
    close(sc_net.socket_fd);
    sc_net.socket_fd = -1;
  }

  sock = socket(AF_INET, SOCK_STREAM, 0);
  if (sock < 0)
  {
    printf("[SC NET] Failed to create socket\n");
    return 0;
  }

  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_port = htons(sc_net.port);
  addr.sin_addr.s_addr = inet_addr(sc_net.host);

  if (addr.sin_addr.s_addr == INADDR_NONE)
  {
    printf("[SC NET] Invalid server address: %s\n", sc_net.host);
    close(sock);
    return 0;
  }

  printf("[SC NET] Connecting to %s:%d...\n", sc_net.host, sc_net.port);

  if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0)
  {
    printf("[SC NET] Connection failed\n");
    close(sock);
    return 0;
  }

  /* Disable Nagle's algorithm for low latency */
  flag = 1;
  setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, (const char *)&flag, sizeof(flag));

  sc_net.socket_fd = sock;
  sc_net.connected = 1;

  printf("[SC NET] Connected to %s:%d\n", sc_net.host, sc_net.port);
  return 1;
}

int sc_net_ping(void)
{
  uint8 cmd = SC_CMD_PING;
  uint8 rsp;

  if (!sc_net_connect())
    return 0;

  if (!sc_send_all(&cmd, 1))
  {
    sc_net.connected = 0;
    return 0;
  }

  if (!sc_recv_exact(&rsp, 1))
  {
    sc_net.connected = 0;
    return 0;
  }

  return (rsp == SC_RSP_PONG) ? 1 : 0;
}

uint32 sc_net_fetch_rom(uint16 game_id, uint8 *dest, uint32 max_size)
{
  uint8 cmd[3];
  uint8 rsp_header[5];
  uint32 rom_size;
  uint32 to_read;

  if (!sc_net_connect())
    return 0;

  /* Send FETCH command + game_id */
  cmd[0] = SC_CMD_FETCH;
  cmd[1] = (game_id >> 8) & 0xFF;
  cmd[2] = game_id & 0xFF;

  if (!sc_send_all(cmd, 3))
  {
    sc_net.connected = 0;
    return 0;
  }

  /* Read response header */
  if (!sc_recv_exact(rsp_header, 5))
  {
    sc_net.connected = 0;
    return 0;
  }

  /* Check for error */
  if (rsp_header[0] == SC_RSP_ERROR)
  {
    uint8 msg_len = rsp_header[1];
    uint8 msg_buf[256];
    if (msg_len > 0)
      sc_recv_exact(msg_buf, msg_len);
    return 0;
  }

  if (rsp_header[0] != SC_RSP_ROMDATA)
    return 0;

  /* Parse ROM size (big-endian) */
  rom_size = ((uint32)rsp_header[1] << 24) |
             ((uint32)rsp_header[2] << 16) |
             ((uint32)rsp_header[3] << 8) |
             ((uint32)rsp_header[4]);

  to_read = (rom_size <= max_size) ? rom_size : max_size;

  /* Read ROM data */
  if (!sc_recv_exact(dest, to_read))
  {
    sc_net.connected = 0;
    return 0;
  }

  /* Drain any excess if ROM was larger than buffer */
  if (rom_size > max_size)
  {
    uint8 drain[4096];
    uint32 remaining = rom_size - max_size;
    while (remaining > 0)
    {
      uint32 chunk = (remaining > sizeof(drain)) ? sizeof(drain) : remaining;
      if (!sc_recv_exact(drain, chunk))
        break;
      remaining -= chunk;
    }
  }

  return to_read;
}

uint32 sc_net_fetch_menudata(uint8 *dest, uint32 max_size)
{
  uint8 cmd = SC_CMD_MENUDATA;
  uint8 rsp_header[5];
  uint32 data_size;
  uint32 to_read;

  if (!sc_net_connect())
    return 0;

  if (!sc_send_all(&cmd, 1))
  {
    sc_net.connected = 0;
    return 0;
  }

  if (!sc_recv_exact(rsp_header, 5))
  {
    sc_net.connected = 0;
    return 0;
  }

  if (rsp_header[0] == SC_RSP_ERROR)
  {
    uint8 msg_len = rsp_header[1];
    uint8 msg_buf[256];
    if (msg_len > 0)
      sc_recv_exact(msg_buf, msg_len);
    return 0;
  }

  if (rsp_header[0] != SC_RSP_MENUDATA)
    return 0;

  data_size = ((uint32)rsp_header[1] << 24) |
              ((uint32)rsp_header[2] << 16) |
              ((uint32)rsp_header[3] << 8) |
              ((uint32)rsp_header[4]);

  to_read = (data_size <= max_size) ? data_size : max_size;

  if (!sc_recv_exact(dest, to_read))
  {
    sc_net.connected = 0;
    return 0;
  }

  if (data_size > max_size)
  {
    uint8 drain[4096];
    uint32 remaining = data_size - max_size;
    while (remaining > 0)
    {
      uint32 chunk = (remaining > sizeof(drain)) ? sizeof(drain) : remaining;
      if (!sc_recv_exact(drain, chunk))
        break;
      remaining -= chunk;
    }
  }

  return to_read;
}

uint16 sc_net_get_queued_game(void)
{
  uint8 cmd = SC_CMD_QUEUE;
  uint8 rsp[3];

  if (!sc_net_connect())
    return 0;

  if (!sc_send_all(&cmd, 1))
  {
    sc_net.connected = 0;
    return 0;
  }

  if (!sc_recv_exact(rsp, 3))
  {
    sc_net.connected = 0;
    return 0;
  }

  if (rsp[0] != SC_RSP_QUEUE)
    return 0;

  return ((uint16)rsp[1] << 8) | (uint16)rsp[2];
}

/* ---- Internal helpers ---- */

static int sc_recv_exact(uint8 *buf, uint32 size)
{
  uint32 received = 0;
  while (received < size)
  {
    int n = recv(sc_net.socket_fd, (char *)(buf + received),
                 (int)(size - received), 0);
    if (n <= 0)
      return 0;
    received += (uint32)n;
  }
  return 1;
}

static int sc_send_all(const uint8 *buf, uint32 size)
{
  uint32 sent = 0;
  while (sent < size)
  {
    int n = send(sc_net.socket_fd, (const char *)(buf + sent),
                 (int)(size - sent), 0);
    if (n <= 0)
      return 0;
    sent += (uint32)n;
  }
  return 1;
}
