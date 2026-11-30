#include "firmware_client.h"
#include "ble_ota_client.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <zephyr/kernel.h>
#include <zephyr/net/socket.h>
#include <zephyr/sys/printk.h>
#include <psa/crypto.h>

static int http_connect(const char *server_ip, uint16_t port)
{
    int sock = zsock_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock < 0) {
        printk("[HTTP] Failed to create socket: %d\n", errno);
        return -1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (zsock_inet_pton(AF_INET, server_ip, &addr.sin_addr) <= 0) {
        printk("[HTTP] Invalid IP address format: %s\n", server_ip);
        zsock_close(sock);
        return -1;
    }

    struct timeval timeout;
    timeout.tv_sec = 10;
    timeout.tv_usec = 0;
    zsock_setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    zsock_setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

    printk("[HTTP] Connecting to %s:%u...\n", server_ip, port);
    if (zsock_connect(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        printk("[HTTP] Connection failed: %d\n", errno);
        zsock_close(sock);
        return -1;
    }

    printk("[HTTP] Connected successfully!\n");
    return sock;
}

int firmware_client_fetch_manifest(const char *server_ip, uint16_t port, parsed_manifest_t *manifest)
{
    int sock = http_connect(server_ip, port);
    if (sock < 0) return -1;

    char req[256];
    snprintf(req, sizeof(req),
             "GET /manifest.json HTTP/1.1\r\n"
             "Host: %s:%u\r\n"
             "User-Agent: SiWx917-Gateway/1.0\r\n"
             "Connection: close\r\n\r\n",
             server_ip, port);

    if (zsock_send(sock, req, strlen(req), 0) < 0) {
        printk("[HTTP] Send GET manifest failed\n");
        zsock_close(sock);
        return -1;
    }

    static char resp_buf[2048];
    int total_bytes = 0;
    int r;

    while (total_bytes < sizeof(resp_buf) - 1) {
        r = zsock_recv(sock, resp_buf + total_bytes, sizeof(resp_buf) - 1 - total_bytes, 0);
        if (r <= 0) break;
        total_bytes += r;
    }
    zsock_close(sock);

    if (total_bytes <= 0) {
        printk("[HTTP] Empty response received for manifest\n");
        return -1;
    }

    resp_buf[total_bytes] = '\0';

    char *body = strstr(resp_buf, "\r\n\r\n");
    if (!body) {
        printk("[HTTP] Invalid HTTP response format\n");
        return -1;
    }
    body += 4;

    return manifest_parse_json(body, manifest);
}

int firmware_client_download_image(const char *server_ip, uint16_t port, const parsed_manifest_t *manifest, uint8_t *buffer, size_t max_buf_size)
{
    if (!manifest || !buffer || manifest->size > max_buf_size) {
        printk("[HTTP Download] Error: Buffer size (%u) insufficient for image (%u)\n",
               (unsigned int)max_buf_size, (unsigned int)manifest->size);
        return -1;
    }

    int sock = http_connect(server_ip, port);
    if (sock < 0) return -1;

    char req[256];
    snprintf(req, sizeof(req),
             "GET %s HTTP/1.1\r\n"
             "Host: %s:%u\r\n"
             "User-Agent: SiWx917-Gateway/1.0\r\n"
             "Connection: close\r\n\r\n",
             manifest->download_url[0] ? manifest->download_url : "/firmware/esp32_app.bin",
             server_ip, port);

    if (zsock_send(sock, req, strlen(req), 0) < 0) {
        printk("[HTTP Download] Send GET firmware failed\n");
        zsock_close(sock);
        return -1;
    }

    /* Stream and verify SHA-256 on the fly using PSA Crypto */
    psa_hash_operation_t hash_op = psa_hash_operation_init();
    psa_status_t status = psa_hash_setup(&hash_op, PSA_ALG_SHA_256);
    if (status != PSA_SUCCESS) {
        printk("[HTTP Download] psa_hash_setup failed: %d\n", status);
        zsock_close(sock);
        return -1;
    }

    static char header_buf[1024];
    int header_bytes = 0;
    bool header_parsed = false;
    char *body_start = NULL;

    /* Read header first */
    while (!header_parsed && header_bytes < sizeof(header_buf) - 1) {
        int r = zsock_recv(sock, header_buf + header_bytes, 1, 0);
        if (r <= 0) break;
        header_bytes += r;
        header_buf[header_bytes] = '\0';

        body_start = strstr(header_buf, "\r\n\r\n");
        if (body_start) {
            body_start += 4;
            header_parsed = true;
        }
    }

    if (!header_parsed) {
        printk("[HTTP Download] Failed to parse HTTP response headers\n");
        zsock_close(sock);
        psa_hash_abort(&hash_op);
        return -1;
    }

    size_t downloaded = 0;
    size_t initial_body_len = (header_buf + header_bytes) - body_start;

    if (initial_body_len > 0) {
        memcpy(buffer, body_start, initial_body_len);
        psa_hash_update(&hash_op, (const uint8_t *)body_start, initial_body_len);
        downloaded += initial_body_len;
    }

    static uint8_t chunk[4096];
    while (downloaded < manifest->size) {
        size_t to_read = sizeof(chunk);
        if (manifest->size - downloaded < to_read) {
            to_read = manifest->size - downloaded;
        }

        int r = zsock_recv(sock, chunk, to_read, 0);
        if (r <= 0) break;

        memcpy(buffer + downloaded, chunk, r);
        psa_hash_update(&hash_op, chunk, r);
        downloaded += r;

        if (downloaded % 65536 < r || downloaded == manifest->size) {
            printk("[HTTP Download] Progress: %u / %u bytes (%.1f%%)\n",
                   (unsigned int)downloaded, (unsigned int)manifest->size,
                   (double)(((float)downloaded / manifest->size) * 100.0f));
        }
    }

    zsock_close(sock);

    uint8_t calculated_sha256[32];
    size_t hash_len = 0;
    status = psa_hash_finish(&hash_op, calculated_sha256, sizeof(calculated_sha256), &hash_len);

    if (downloaded != manifest->size) {
        printk("[HTTP Download] Incomplete download: Received %u / Expected %u bytes\n",
               (unsigned int)downloaded, (unsigned int)manifest->size);
        return -2;
    }

    if (status != PSA_SUCCESS || memcmp(calculated_sha256, manifest->sha256_bin, 32) != 0) {
        printk("[HTTP Download] Download SHA-256 Digest Mismatch!\n");
        return -3;
    }

    printk("[HTTP Download] Firmware image download and SHA-256 verification SUCCESSFUL!\n");
    return 0;
}

int firmware_client_download_and_stream(const char *server_ip, uint16_t port, const parsed_manifest_t *manifest)
{
    if (!manifest || manifest->size == 0) {
        printk("[HTTP Stream] Error: Invalid manifest\n");
        return -1;
    }

    int sock = http_connect(server_ip, port);
    if (sock < 0) return -1;

    char req[256];
    snprintf(req, sizeof(req),
             "GET %s HTTP/1.1\r\n"
             "Host: %s:%u\r\n"
             "User-Agent: SiWx917-Gateway/1.0\r\n"
             "Connection: close\r\n\r\n",
             manifest->download_url[0] ? manifest->download_url : "/firmware/esp32_app.bin",
             server_ip, port);

    if (zsock_send(sock, req, strlen(req), 0) < 0) {
        printk("[HTTP Stream] Send GET firmware failed\n");
        zsock_close(sock);
        return -1;
    }

    psa_hash_operation_t hash_op = psa_hash_operation_init();
    psa_status_t status = psa_hash_setup(&hash_op, PSA_ALG_SHA_256);
    if (status != PSA_SUCCESS) {
        printk("[HTTP Stream] psa_hash_setup failed: %d\n", status);
        zsock_close(sock);
        return -1;
    }

    static char header_buf[1024];
    int header_bytes = 0;
    bool header_parsed = false;
    char *body_start = NULL;

    while (!header_parsed && header_bytes < sizeof(header_buf) - 1) {
        int r = zsock_recv(sock, header_buf + header_bytes, 1, 0);
        if (r <= 0) break;
        header_bytes += r;
        header_buf[header_bytes] = '\0';
        body_start = strstr(header_buf, "\r\n\r\n");
        if (body_start) {
            body_start += 4;
            header_parsed = true;
        }
    }

    if (!header_parsed) {
        printk("[HTTP Stream] Failed to parse HTTP response headers\n");
        zsock_close(sock);
        psa_hash_abort(&hash_op);
        return -1;
    }

    size_t downloaded = 0;
    uint32_t seq = 0;
    size_t initial_body_len = (header_buf + header_bytes) - body_start;

    if (initial_body_len > 0) {
        psa_hash_update(&hash_op, (const uint8_t *)body_start, initial_body_len);
        size_t sent_init = 0;
        while (sent_init < initial_body_len) {
            uint16_t chunk_len = (initial_body_len - sent_init > OTA_CHUNK_MAX_PAYLOAD) ? OTA_CHUNK_MAX_PAYLOAD : (uint16_t)(initial_body_len - sent_init);
            int err = ble_ota_client_send_chunk(seq++, (const uint8_t *)body_start + sent_init, chunk_len);
            if (err != 0) {
                zsock_close(sock);
                psa_hash_abort(&hash_op);
                return err;
            }
            sent_init += chunk_len;
            k_msleep(5);
        }
        downloaded += initial_body_len;
    }

    static uint8_t chunk[OTA_CHUNK_MAX_PAYLOAD];
    while (downloaded < manifest->size) {
        size_t to_read = sizeof(chunk);
        if (manifest->size - downloaded < to_read) {
            to_read = manifest->size - downloaded;
        }

        int r = zsock_recv(sock, chunk, to_read, 0);
        if (r <= 0) break;

        psa_hash_update(&hash_op, chunk, r);

        int err = ble_ota_client_send_chunk(seq++, chunk, r);
        if (err != 0) {
            printk("[HTTP Stream] Send BLE chunk failed at seq %u\n", (unsigned int)(seq - 1));
            zsock_close(sock);
            psa_hash_abort(&hash_op);
            return err;
        }

        downloaded += r;
        k_msleep(5);

        if (seq % 100 == 0 || downloaded == manifest->size) {
            printk("[HTTP Stream] Progress: %u / %u bytes (%.1f%%)\n",
                   (unsigned int)downloaded, (unsigned int)manifest->size,
                   (double)(((float)downloaded / manifest->size) * 100.0f));
        }
    }

    zsock_close(sock);

    uint8_t calculated_sha256[32];
    size_t hash_len = 0;
    status = psa_hash_finish(&hash_op, calculated_sha256, sizeof(calculated_sha256), &hash_len);

    if (downloaded != manifest->size) {
        printk("[HTTP Stream] Incomplete download: Received %u / Expected %u bytes\n",
               (unsigned int)downloaded, (unsigned int)manifest->size);
        return -2;
    }

    if (status != PSA_SUCCESS || memcmp(calculated_sha256, manifest->sha256_bin, 32) != 0) {
        printk("[HTTP Stream] Download SHA-256 Digest Mismatch!\n");
        return -3;
    }

    printk("[HTTP Stream] Firmware streamed to BLE & SHA-256 verified SUCCESSFUL!\n");
    return 0;
}
