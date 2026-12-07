// A directory of its own for a test that drives widgets with random input: a file dialog creates folders (and takes the home folder as its
// start), so the program works in a new directory under /tmp, with HOME pointing at it, and removes it when it ends.
// No standard library: C only.
#pragma once

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

class ScratchDir
{
public:
    ScratchDir()
    {
        strcpy(path_, "/tmp/igui_g3_XXXXXX");
        if (!mkdtemp(path_))
        {
            path_[0] = '\0';
            return;
        }
        if (chdir(path_) != 0) path_[0] = '\0';
        setenv("HOME", path_, 1);
    }
    ~ScratchDir()
    {
        if (!path_[0]) return;
        if (chdir("/") != 0) return;
        removeTree(path_, 0);
    }
    ScratchDir(const ScratchDir&) = delete;
    ScratchDir& operator=(const ScratchDir&) = delete;
    const char* path() const
    {
        return path_;
    }

    // The path as an absolute one, taken before the program changes its directory.
    static void absolute(const char* in, char* out, size_t size)
    {
        if (in[0] == '/')
        {
            snprintf(out, size, "%s", in);
            return;
        }
        char cwd[1024];
        if (!getcwd(cwd, sizeof cwd)) cwd[0] = '\0';
        snprintf(out, size, "%s/%s", cwd, in);
    }

private:
    static void removeTree(const char* dir, int depth)
    {
        if (depth > 32) return;
        DIR* d = opendir(dir);
        if (!d) return;
        while (dirent* e = readdir(d))
        {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            char child[1024];
            snprintf(child, sizeof child, "%s/%s", dir, e->d_name);
            struct stat st;
            if (lstat(child, &st) != 0) continue;
            if (S_ISDIR(st.st_mode)) removeTree(child, depth + 1);
            else unlink(child);
        }
        closedir(d);
        rmdir(dir);
    }

    char path_[64];
};
