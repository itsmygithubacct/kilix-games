#include "terminal_lander.h"
#include "kilix_state.h"
#include <string.h>
#include <stdio.h>

static kilixstate_store store;
static int previous[9];

void logbook_open(void)
{
    kilixstate_options opt;
    kilixstate_options_init(&opt);
    opt.app_id="terminal-lander";
    opt.filename="flight-log.v1";
    if (kilixstate_store_init(&store,&opt)!=KILIXSTATE_OK) return;
    size_t size;
    int *v=previous;
    if (kilixstate_load(&store,v,sizeof previous,&size)!=KILIXSTATE_OK || size!=sizeof previous ||
        v[0]<1 || v[0]>SITE_COUNT || v[1]<0 || v[2]<0 || v[2]>=DIFF_COUNT ||
        v[3]<0 || v[3]>=PILOT_COUNT || v[4]<0 || v[4]>4 || (unsigned)v[5]>1 ||
        v[6]<1 || v[6]>v[0] || (unsigned)v[7]>1 || (unsigned)v[8]>=1u<<SITE_COUNT) return;
    G.unlocked=v[0]; G.best=v[1]; G.difficulty=v[2]; G.pilot=v[3];
    G.volume=v[4]; G.simple=v[5]; G.departure=v[6]; G.expedition=v[7]; G.seals=(unsigned)v[8];
}

void logbook_sync(void)
{
    int v[]={G.unlocked,G.best,G.difficulty,G.pilot,G.volume,G.simple,G.departure,G.expedition,(int)G.seals};
    if (!store.initialized || !memcmp(previous,v,sizeof v)) return;
    if (kilixstate_save(&store,v,sizeof v)==KILIXSTATE_OK) memcpy(previous,v,sizeof v);
}

void logbook_close(void) { kilixstate_store_close(&store); }
