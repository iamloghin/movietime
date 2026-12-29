/* A person's page from MovieTime: GET /api/v1/person/{tmdb id or nm…}. */
#ifndef SB_MTPERSON_H
#define SB_MTPERSON_H

#define MT_CRED_MAX 48

typedef struct {
  char id[16], type[8], name[128], poster[300], role[96];
  int year;
  float pop;
} MtCredit;

typedef struct {
  char id[24], imdb[16], name[128], photo[400], bio[1200];
  char birthday[16], deathday[16], place[96], dept[40];
  MtCredit acting[MT_CRED_MAX], directing[MT_CRED_MAX], writing[MT_CRED_MAX], creator[MT_CRED_MAX];
  int nActing, nDirecting, nWriting, nCreator;
  int state; /* 0 idle, 1 loading, 2 ready, 3 missing */
} MtPerson;

typedef void (*MtPersonCb)(const MtPerson *p, void *ud);
void mt_person_ask(const char *who, MtPersonCb cb, void *ud);
const MtPerson *mt_person_cached(const char *who);
#endif
