/* SPDX-License-Identifier: CC0-1.0 */

#include "lcd_player_lrc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LRC_LINES 256

struct lcd_lrc_entry {
    uint32_t time;
    long offset;
};

static const char *parse_timestamp(const char *tag, uint32_t *time)
{
    if (*tag++ != '[' || *tag < '0' || *tag > '9') {
        return NULL;
    }
    char *tail;
    const unsigned long minutes = strtoul(tag, &tail, 10);
    if (*tail != ':' || minutes > UINT32_MAX / 60000 || tail[1] < '0' || tail[1] > '5' ||
            tail[2] < '0' || tail[2] > '9') {
        return NULL;
    }
    uint64_t millis = minutes * 60000ULL + ((tail[1] - '0') * 10 + tail[2] - '0') * 1000;
    tail += 3;
    if (*tail == '.') {
        ++tail;
        int place = 100;
        while (*tail >= '0' && *tail <= '9' && place > 0) {
            millis += (*tail++ - '0') * place;
            place /= 10;
        }
    }
    if (*tail != ']' || millis > UINT32_MAX) {
        return NULL;
    }
    *time = (uint32_t)millis;
    return tail + 1;
}

static void copy_prefix(char *out, size_t capacity, const char *source, size_t length)
{
    size_t size = length < capacity ? length : capacity - 1;
    if (size < length) {
        while (size && ((unsigned char)source[size] & 0xc0) == 0x80) {
            --size;
        }
    }
    memcpy(out, source, size);
    out[size] = '\0';
}

static int compare_entries(const void *first, const void *second)
{
    const lcd_lrc_entry_t *a = first;
    const lcd_lrc_entry_t *b = second;
    if (a->time != b->time) {
        return a->time < b->time ? -1 : 1;
    }
    return (a->offset > b->offset) - (a->offset < b->offset);
}

void lcd_lrc_load(lcd_lrc_t *lrc, const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        return;
    }
    lrc->entries = malloc(MAX_LRC_LINES * sizeof(*lrc->entries));
    bool valid = lrc->entries != NULL;
    char line[512];
    long offset;
    while (valid && (offset = ftell(file)) >= 0 && fgets(line, sizeof(line), file)) {
        const char *start = line;
        if (offset == 0 && strncmp(line, "\xef\xbb\xbf", 3) == 0) {
            start += 3;
        }
        const char *tag_end = strchr(start, ']');
        if (tag_end && strncmp(start, "[ti:", 4) == 0) {
            copy_prefix(lrc->title, sizeof(lrc->title), start + 4, tag_end - (start + 4));
        } else if (tag_end && strncmp(start, "[ar:", 4) == 0) {
            copy_prefix(lrc->artist, sizeof(lrc->artist), start + 4, tag_end - (start + 4));
        }

        uint32_t time;
        const char *text = start;
        const char *after;
        while ((after = parse_timestamp(text, &time))) {
            text = after;
        }
        while (start < text && (after = parse_timestamp(start, &time))) {
            if (lrc->count == MAX_LRC_LINES) {
                valid = false;
                break;
            }
            lrc->entries[lrc->count++] = (lcd_lrc_entry_t){time, offset + (text - line)};
            start = after;
        }
    }
    fclose(file);
    if (!valid || !lrc->title[0] || !lrc->count) {
        lcd_lrc_release(lrc);
        return;
    }
    qsort(lrc->entries, lrc->count, sizeof(*lrc->entries), compare_entries);
    lrc->cached_next = SIZE_MAX;
}

static bool read_lyric(FILE *file, long offset, char *out)
{
    char line[512];
    if (fseek(file, offset, SEEK_SET) != 0) {
        return false;
    }
    if (!fgets(line, sizeof(line), file)) {
        out[0] = '\0';
        return feof(file);
    }
    copy_prefix(out, BT_SPEAKER_TEXT_BYTES, line, strcspn(line, "\r\n"));
    return true;
}

bool lcd_lrc_get_lines(lcd_lrc_t *lrc, const char *path, const bt_speaker_playback_t *playback,
                       const char **current, const char **next)
{
    if (!lrc->count || !playback->connected || !playback->position_known ||
            strcmp(lrc->title, playback->title) || (lrc->artist[0] && strcmp(lrc->artist, playback->artist))) {
        return false;
    }

    size_t lower = 0;
    size_t upper = lrc->count;
    while (lower < upper) {
        const size_t mid = lower + (upper - lower) / 2;
        if (lrc->entries[mid].time <= playback->position_ms) {
            lower = mid + 1;
        } else {
            upper = mid;
        }
    }
    if (lower != lrc->cached_next) {
        FILE *file = fopen(path, "rb");
        if (!file) {
            return false;
        }
        lrc->current[0] = '\0';
        lrc->next[0] = '\0';
        const bool valid = (!lower || read_lyric(file, lrc->entries[lower - 1].offset, lrc->current)) &&
                            (lower >= lrc->count || read_lyric(file, lrc->entries[lower].offset, lrc->next));
        fclose(file);
        lrc->cached_next = valid ? lower : SIZE_MAX;
        if (!valid) {
            return false;
        }
    }
    *current = lrc->current;
    *next = lrc->next;
    return true;
}

void lcd_lrc_release(lcd_lrc_t *lrc)
{
    free(lrc->entries);
    *lrc = (lcd_lrc_t){0};
}
