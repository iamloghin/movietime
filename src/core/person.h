/* One person from the MovieTime backend: photo, and credits merged into one list. */
#ifndef SB_PERSON_H
#define SB_PERSON_H
#include "core/stremio.h"

#define PERSON_CRED 48
#define PERSON_ROWS 4
#define PERSON_FLAT 96

typedef struct {
  char id[SB_ID], type[8], name[128], poster[512], role[96];
  int year;
  float popularity;
} PersonCred;

typedef struct {
  char id[24], imdb[16], name[128], photo[512], bio[1200];
  char birthday[16], deathday[16], place[96], dept[40];
  PersonCred row[PERSON_ROWS][PERSON_CRED];
  int n[PERSON_ROWS]; /* 0 acting, 1 directing, 2 writing, 3 creator */
  int ok, missing;
} PersonPage;

int person_id_ok(const char *id);
int person_parse(const char *json, PersonPage *out);
/* acting, directing, writing and creator, one title once, most popular first */
int person_flat(const PersonPage *p, PersonCred *out, int max);
/* GET /api/v1/person/{id} with the profile header. cb gets NULL on 401/404/timeout. */
void person_fetch(const char *id, void (*cb)(const PersonPage *p, void *ud), void *ud);

#endif
