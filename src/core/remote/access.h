/* 本机套接字的受限入口。对端不能指定内部连接号或认证级别。 */
#ifndef YC_REMOTE_ACCESS_H
#define YC_REMOTE_ACCESS_H
#include "proto/msg.h"
#include <stdbool.h>
#include <stdint.h>

bool yc_remote_connect(uint32_t id, const yc_msg *hello, bool owner);
bool yc_remote_active(uint32_t id);
bool yc_remote_expired(uint32_t id);
bool yc_remote_web(uint32_t id);
void yc_remote_defaults_changed(void);
void yc_remote_disconnect(uint32_t id);
void yc_remote_shutdown(void);
bool yc_remote_hello(uint32_t id);
bool yc_remote_admit(yc_msg *m);
bool yc_remote_current(const yc_msg *m);
uint32_t yc_remote_filter(const yc_msg *m, uint32_t to);
yc_msg *yc_remote_projection(const yc_msg *m, uint32_t *to, uint32_t *web);
void yc_remote_changed(const yc_msg *m, uint32_t to);
void yc_remote_command(yc_msg *m);
void yc_remote_decision(int64_t thread, int seq, const char *choice);
void yc_remote_close(uint32_t id);   /* clients.c */
bool yc_term_claim(int64_t root, int slot, int gen, uint64_t *lease);
bool yc_term_write_allowed(const yc_msg *m);
int yc_term_viewer(int64_t root, int slot, uint32_t client);
#endif
