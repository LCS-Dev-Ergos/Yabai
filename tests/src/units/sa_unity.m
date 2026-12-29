// The embedded payload and loader, empty here.
unsigned char __src_osax_payload[1];
unsigned int __src_osax_payload_len;
unsigned char __src_osax_loader[1];
unsigned int __src_osax_loader_len;

#include "../../../src/sa/sa_unity.m"
#include "../units.h"

char *const unit_osax_bin_payload = osax_bin_payload;
char *const unit_osax_bin_loader = osax_bin_loader;

UNIT_EXPORT(scripting_addition_prepare_binaries)
UNIT_EXPORT(scripting_addition_parse_sudo_uid)
UNIT_EXPORT(scripting_addition_login_uid)
UNIT_EXPORT(scripting_addition_parse_handshake)
UNIT_EXPORT(scripting_addition_read_handshake)
UNIT_EXPORT(scripting_addition_request_handshake)
