#ifndef FIRMWARE_CLIENT_H
#define FIRMWARE_CLIENT_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "manifest_verify.h"

#define DEFAULT_SERVER_IP   "10.199.143.169"
#define DEFAULT_SERVER_PORT 8080

int firmware_client_fetch_manifest(const char *server_ip, uint16_t port, parsed_manifest_t *manifest);
int firmware_client_download_image(const char *server_ip, uint16_t port, const parsed_manifest_t *manifest, uint8_t *buffer, size_t max_buf_size);
int firmware_client_download_and_stream(const char *server_ip, uint16_t port, const parsed_manifest_t *manifest);

#endif /* FIRMWARE_CLIENT_H */
