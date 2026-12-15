#include "fishtank.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int checks;
#define CHECK(expr) do { ++checks; if (!(expr)) { \
    fprintf(stderr, "rule %d failed at line %d: %s\n", checks, __LINE__, #expr); \
    exit(1); } } while (0)

int main(void)
{
    unsetenv("KILIX_FISHTANK_AUDIO_VOLUME");
    game_init(900,540,19);
    G.screen = TITLE;
    for (int i=0;i<400;++i) game_tick();
    CHECK(P.species == 0);
    game_handle_key(KEY_ENTER);
    CHECK(G.mode == RUSH && G.dive == 0 && G.screen == WATER);
    for (int i=0;i<7;++i) game_handle_key(' ');
    CHECK(G.rations == 0 && game_count_food() == 20);
    game_handle_key('s');
    CHECK(game_count_sharks()==0);
    game_handle_key('p');
    int ticks = G.ticksLeft;
    game_handle_key(' ');
    game_tick();
    CHECK(G.ticksLeft == ticks && game_count_food()==20);
    game_handle_key('p');
    CHECK(!G.paused);
    game_handle_key(KEY_ESC);
    CHECK(G.screen==WATER && G.paused && G.choice==0 && reef_menu_rows()==5);
    game_handle_key(KEY_DOWN);
    game_handle_key(KEY_ENTER);
    game_tick();
    CHECK(G.paused && G.showHelp && G.ticksLeft==ticks);
    game_handle_key(KEY_ESC);
    CHECK(G.paused && !G.showHelp && G.choice==1);
    game_handle_key(KEY_DOWN);
    game_handle_key(KEY_ENTER);
    CHECK(G.screen==OPTIONS && G.choice==0 && G.paused);
    game_handle_key(KEY_LEFT);
    game_tick();
    CHECK(P.difficulty==1 && G.ticksLeft==ticks);
    game_handle_key(KEY_ESC);
    CHECK(G.screen==WATER && G.paused && G.choice==2);
    int top=reef_menu_top(), step=reef_menu_step();
    CHECK(reef_menu_row(top-1)==-1 && reef_menu_row(top+5*step)==-1);
    CHECK(reef_menu_row(top+4*step)==4 && reef_menu_row(top+step-1)==-1);
    G.mouseY=top+4*step;
    G.mouseX=0;
    game_handle_key(KEY_MOUSE);
    CHECK(G.paused && !G.quit && G.choice==2);
    G.mouseX=G.W/2;
    game_handle_key(KEY_MOUSE_MOVE);
    CHECK(G.paused && !G.quit && G.choice==4);
    G.mouseY=top+step-1;
    game_handle_key(KEY_MOUSE);
    CHECK(G.paused && !G.quit && G.choice==4);
    game_handle_key(KEY_DOWN);
    CHECK(G.paused && G.choice==0);
    game_handle_key(KEY_ESC);
    CHECK(!G.paused && G.ticksLeft==ticks && G.rations==0 && game_count_food()==20);
    game_handle_key(KEY_ESC);
    G.mouseY=top;
    game_handle_key(KEY_MOUSE);
    CHECK(!G.paused && G.ticksLeft==ticks && !G.quit);
    game_handle_key('j');
    game_tick();
    CHECK(G.ticksLeft == ticks && G.screen==LOGBOOK);
    game_handle_key(KEY_ENTER);
    memset(G.food,0,sizeof G.food);
    Fish *fish = &G.fish[0];
    G.food[0] = (Food){.active=true,.x=fish->x,.y=fish->y,.life=5};
    game_tick();
    CHECK(G.progress==1 && fish->rested>0 && !G.food[0].active);
    G.food[0] = (Food){.active=true,.x=fish->x,.y=fish->y,.life=5};
    for (int i=1;i<MAX_FISH;++i) G.fish[i].rested=1;
    game_tick();
    CHECK(G.progress==1 && G.food[0].active);
    for (int i=G.progress;i<reef_goal();++i) reef_bite(fish);
    reef_tick();
    CHECK(G.dive==1 && P.awards==1);
    reef_bite(fish); reef_bite(fish);
    CHECK(G.progress==1);
    for (int i=1;i<reef_goal();++i) reef_bite(&G.fish[i]);
    reef_tick();
    CHECK(G.dive==2 && P.awards==2);
    Fish other = {.species=(G.target+1)%8};
    reef_bite(&other);
    CHECK(G.progress==0);
    G.ticksLeft=541; reef_tick();
    CHECK(G.tideTicks==360);
    other.x=reef_tide_x(); int score=G.score;
    reef_bite(&other);
    CHECK(G.score==score+60);
    for (int i=0;i<reef_goal();++i) {
        other.species=G.target;
        reef_bite(&other);
    }
    reef_tick();
    CHECK(G.screen==SUMMARY && G.completed==3 && P.record[1]==G.score && P.awards==3);
    int record=P.record[1];
    reef_start(RUSH); G.ticksLeft=1; reef_tick();
    CHECK(G.completed==0 && G.screen==SUMMARY && P.record[1]==record);
    reef_start(TANK);
    G.food[0] = (Food){.active=true,.x=45,.y=G.groundY,.life=3};
    game_tick();
    CHECK(G.clarity<100 && !G.food[0].active);
    G.clarity=20;
    reef_bite(&G.fish[0]); CHECK(G.fish[0].rested>4);
    game_handle_key('w'); game_tick(); game_handle_key('w');
    CHECK(G.filterTicks==299 && G.clarity>20);
    game_handle_key('d');
    G.mouseX=G.W/2; game_handle_key(KEY_MOUSE);
    CHECK(P.place[0]==50 && !G.placing);
    game_handle_key('o'); game_handle_key(KEY_LEFT);
    CHECK(P.difficulty==0);
    game_handle_key(KEY_DOWN); game_handle_key(KEY_RIGHT);
    CHECK(P.volume==80);
    game_handle_key(KEY_DOWN); game_handle_key(KEY_ENTER);
    CHECK(P.simple==1);
    game_handle_key(KEY_ESC);
    CHECK(G.screen==WATER);
    profile_open(); profile_save(); profile_close();
    int mask=P.species; profile_defaults(); profile_open();
    CHECK(P.record[1]==record && P.species==mask && P.place[0]==50 &&
          P.awards==3 && P.volume==80 && P.difficulty==0 && P.simple==1);
    profile_close();
    char path[4096];
    snprintf(path,sizeof path,"%s/kilix-fishtank/reef-v1",getenv("XDG_DATA_HOME"));
    FILE *f=fopen(path,"wb");
    CHECK(f!=NULL);
    fputs("damaged",f); fclose(f);
    profile_defaults(); profile_open();
    CHECK(P.awards==0 && P.volume==70 && P.record[1]==0);
    profile_close();
    /* a logbook saved at the old untouched default of 18 loads at 70 */
    profile_defaults(); P.volume=18; P.awards=2; profile_open(); profile_save(); profile_close();
    profile_defaults(); P.volume=0; profile_open();
    CHECK(P.volume==70);
    P.volume=30; profile_save(); profile_close();
    profile_defaults(); profile_open();
    CHECK(P.volume==30);
    profile_close();
    game_handle_key(KEY_ESC);
    game_handle_key(KEY_UP);
    game_handle_key(KEY_UP);
    CHECK(G.paused && G.choice==3);
    game_handle_key(KEY_ENTER);
    CHECK(G.screen==TITLE && G.choice==0 && !G.paused && !G.quit);
    game_handle_key(KEY_ESC);
    CHECK(G.screen==TITLE && G.choice==4 && reef_menu_rows()==5 && !G.quit);
    game_handle_key(KEY_ENTER);
    CHECK(G.quit);
    printf("PASS: %d reef and profile checks\n",checks);
    return 0;
}
