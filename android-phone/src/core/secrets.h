/* Per-profile provider keys. The plaintext is sent to the MovieTime backend and is not kept on disk.
   GET returns presence, a masked last four, and updated_at only. */
#ifndef SB_SECRETS_H
#define SB_SECRETS_H
#include <stddef.h>

int secrets_provider_count(void);
const char *secrets_provider_id(int i);
const char *secrets_provider_label(int i);

void secrets_refresh(void);          /* GET presence; 404 leaves the page usable */
void secrets_forget(void);           /* sign-out: drop the in-memory presence table */
void secrets_tick(void);
int  secrets_ready(void);            /* a GET has finished, successfully or not */
int  secrets_unavailable(void);      /* the route answered 404 or never answered */
int  secrets_present(const char *provider);
const char *secrets_last4(const char *provider);
const char *secrets_updated(const char *provider);

typedef void (*SecretsCb)(int ok, const char *err, void *ud);
/* PUT {"value":"..."}. The caller's buffer is wiped before this returns from the reply path;
   callers must wipe their own copy after handing it over. */
void secrets_put(const char *provider, char *value, SecretsCb cb, void *ud);
void secrets_remove(const char *provider, SecretsCb cb, void *ud);
void secrets_wipe(char *s, size_t n);

/* 1 when the JSON is a secrets listing. Fills the in-memory presence table. */
int secrets_parse(const char *json);

#endif
