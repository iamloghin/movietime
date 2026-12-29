/* A person's page from MovieTime: GET /api/v1/person/{tmdbPersonId|nm…}. */
#ifndef SB_PERSON_H
#define SB_PERSON_H
#include "core/stremio.h"

#define PERSON_CRED 60
#define PERSON_BIO 1200
#define PERSON_TITLES 96

typedef struct {
  Item it;
  char character[96];
  char job[64];
  double popularity;
  int year;
} PersonCredit;

typedef struct {
  char id[24];
  char imdb[16];
  char name[128];
  char photo[512];
  char bio[PERSON_BIO];
  char birthday[16];
  char deathday[16];
  char place[96];
  char dept[48];
  PersonCredit acting[PERSON_CRED], directing[PERSON_CRED], writing[PERSON_CRED], creator[PERSON_CRED];
  int nActing, nDirecting, nWriting, nCreator;
} PersonPage;

int person_id_ok(const char *id);
int person_parse(const char *json, PersonPage *out);
/* acting, directing, writing and creator credits, one title each, most popular first */
int person_merge(const PersonPage *p, Item *out, int max);
#endif
