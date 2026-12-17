/*
 * ChihiroStation: a file's path from a descriptor of it, which xbased reads from /proc/self/fd on Linux (the disc's
 * folder, for the key beside it): the PS5 has no /proc, so the files the libretro core opens for xbased are named
 * here, and any descriptor of one (a dup, or the file opened again) is matched by its device and inode.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#define FILES 16
static struct
{
    dev_t dev;
    ino_t ino;
    char path[1024];
} files[FILES];
static int count, next;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

void xbased_ps5_name_file(const char *path)
{
    struct stat st;
    if (!path || stat(path, &st) != 0)
        return;
    pthread_mutex_lock(&lock);
    int i = 0;
    while (i < count && !(files[i].dev == st.st_dev && files[i].ino == st.st_ino))
        ++i;
    if (i == count)
    {
        if (count < FILES)
            i = count++;
        else
            i = next++ % FILES;
    }
    files[i].dev = st.st_dev;
    files[i].ino = st.st_ino;
    snprintf(files[i].path, sizeof(files[i].path), "%s", path);
    pthread_mutex_unlock(&lock);
}

int xbased_ps5_fd_path(int fd, char *out, size_t cap)
{
    struct stat st;
    if (fstat(fd, &st) != 0 || !out || !cap)
        return 0;
    int found = 0;
    pthread_mutex_lock(&lock);
    for (int i = 0; i < count && !found; ++i)
        if (files[i].dev == st.st_dev && files[i].ino == st.st_ino)
        {
            snprintf(out, cap, "%s", files[i].path);
            found = 1;
        }
    pthread_mutex_unlock(&lock);
    return found;
}
