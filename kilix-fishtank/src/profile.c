#include "fishtank.h"
#include "kilix_state.h"
#include "kilix_state_codec.h"
#include <string.h>

Profile P;
static kilixstate_store store;

/* The sounds are levelled for this setting (docs/audio-levels.json). */
enum { DEFAULT_VOLUME = 70, OLD_DEFAULT_VOLUME = 18 };

void profile_defaults(void)
{
    P = (Profile){ .volume = DEFAULT_VOLUME, .difficulty = 1, .place = {22, 54, 78} };
}

void profile_open(void)
{
    kilixstate_options opts;
    kilixstate_options_init(&opts);
    opts.app_id = "kilix-fishtank";
    opts.filename = "reef-v1";
    if (kilixstate_store_init(&store, &opts) != KILIXSTATE_OK) return;
    uint8_t data[32];
    size_t size;
    if (kilixstate_load(&store, data, sizeof data, &size) != KILIXSTATE_OK) return;
    kilixstate_reader r;
    kilixstate_reader_init(&r, data, size);
    uint8_t version, fields[8];
    Profile read = P;
    if (!kilixstate_read_u8(&r, &version) || version != 1) return;
    for (int i = 0; i < 3; ++i) {
        int32_t record;
        if (!kilixstate_read_i32(&r, &record) || record < 0) return;
        read.record[i] = record;
    }
    if (!kilixstate_read_bytes(&r, fields, sizeof fields) ||
        !kilixstate_reader_require_finished(&r) || fields[1] > 3 ||
        fields[5] > 100 || fields[6] > 2 || fields[7] > 1) return;
    for (int i = 0; i < 3; ++i) {
        if (fields[2+i] < 5 || fields[2+i] > 95) return;
        read.place[i] = fields[2+i];
    }
    read.species = fields[0]; read.awards = fields[1];
    read.volume = fields[5]; read.difficulty = fields[6]; read.simple = fields[7];
    /* The settings slider moves in steps of ten, so 18 can only be the old
     * default that was never touched: give those players the new one. */
    if (read.volume == OLD_DEFAULT_VOLUME) read.volume = DEFAULT_VOLUME;
    P = read;
}

void profile_save(void)
{
    if (!store.initialized) return;
    uint8_t data[32];
    kilixstate_writer w;
    kilixstate_writer_init(&w, data, sizeof data);
    kilixstate_write_u8(&w, 1);
    for (int i = 0; i < 3; ++i) kilixstate_write_i32(&w, P.record[i]);
    uint8_t fields[] = {P.species, P.awards, P.place[0], P.place[1],
                        P.place[2], P.volume, P.difficulty, P.simple};
    kilixstate_write_bytes(&w, fields, sizeof fields);
    if (kilixstate_save(&store, data, kilixstate_writer_size(&w)) != KILIXSTATE_OK) {
        G.toast = "Logbook could not be saved"; G.toastTicks = 180;
    }
}

void profile_close(void)
{
    if (store.initialized) kilixstate_store_close(&store);
}
