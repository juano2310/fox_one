#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <furi.h>
#include <furi_hal_bt.h>

/* The phone link on a PC: instead of a BLE serial service, a TCP socket on
 * 127.0.0.1 carries exactly the same bytes (the frames of docs/PROTOCOL.md).
 * One client at a time, like one phone. The port is FOX_HOST_PORT, or 7341. */

#define TAG "FuriHalBt"
#define DEFAULT_PORT 7341

static FuriHalBtSerialRxCallback rx_callback;
static FuriHalBtStatusCallback status_callback;
static void* callback_context;

static pthread_mutex_t client_lock = PTHREAD_MUTEX_INITIALIZER;
static int client_fd = -1;

static void set_client(int fd) {
    pthread_mutex_lock(&client_lock);
    client_fd = fd;
    pthread_mutex_unlock(&client_lock);
}

static void* server_thread(void* arg) {
    const int server_fd = (int)(intptr_t)arg;
    for(;;) {
        const int fd = accept(server_fd, NULL, NULL);
        if(fd < 0) {
            if(errno == EINTR) {
                continue;
            }
            FURI_LOG_E(TAG, "accept failed: %s", strerror(errno));
            return NULL;
        }
        const int one = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        set_client(fd);
        if(status_callback) {
            status_callback(true, callback_context);
        }

        uint8_t buffer[512];
        for(;;) {
            const ssize_t count = recv(fd, buffer, sizeof(buffer), 0);
            if(count > 0) {
                if(rx_callback) {
                    rx_callback(buffer, (size_t)count, callback_context);
                }
            } else if(count == 0 || errno != EINTR) {
                break;
            }
        }

        set_client(-1);
        close(fd);
        if(status_callback) {
            status_callback(false, callback_context);
        }
    }
}

void furi_hal_bt_set_callbacks(FuriHalBtSerialRxCallback rx, FuriHalBtStatusCallback status, void* context) {
    rx_callback = rx;
    status_callback = status;
    callback_context = context;
}

void furi_hal_bt_init(const char* device_name) {
    const char* port_text = getenv("FOX_HOST_PORT");
    const int port = port_text ? atoi(port_text) : DEFAULT_PORT;

    const int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    furi_check(server_fd >= 0);
    const int one = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK); /* this machine only */
    address.sin_port = htons((uint16_t)port);
    if(bind(server_fd, (struct sockaddr*)&address, sizeof(address)) != 0 || listen(server_fd, 1) != 0) {
        FURI_LOG_E(TAG, "Cannot listen on 127.0.0.1:%d: %s", port, strerror(errno));
        furi_crash("host link");
    }

    pthread_t thread;
    furi_check(pthread_create(&thread, NULL, server_thread, (void*)(intptr_t)server_fd) == 0);
    pthread_detach(thread);
    FURI_LOG_I(TAG, "%s is listening on 127.0.0.1:%d", device_name, port);
}

uint32_t furi_hal_bt_get_passkey(void) {
    return 0; /* a local socket, nothing to pair */
}

void furi_hal_bt_set_fast_link(bool fast) {
    (void)fast; /* a local socket has no connection interval */
}

bool furi_hal_bt_is_connected(void) {
    pthread_mutex_lock(&client_lock);
    const bool connected = client_fd >= 0;
    pthread_mutex_unlock(&client_lock);
    return connected;
}

bool furi_hal_bt_serial_tx(const uint8_t* data, size_t length) {
    bool ok = false;
    pthread_mutex_lock(&client_lock);
    if(client_fd >= 0) {
        ok = true;
        size_t sent = 0;
        while(sent < length) {
            const ssize_t count = send(client_fd, data + sent, length - sent, MSG_NOSIGNAL);
            if(count > 0) {
                sent += (size_t)count;
            } else if(errno != EINTR) {
                ok = false;
                break;
            }
        }
    }
    pthread_mutex_unlock(&client_lock);
    return ok;
}
