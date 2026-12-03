/*
 * Copyright (c) 2026. IRIX port.
 * DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
 *
 * This code is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 only, as
 * published by the Free Software Foundation.  Oracle designates this
 * particular file as subject to the "Classpath" exception as provided
 * by Oracle in the LICENSE file that accompanied this code.
 *
 * This code is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
 * version 2 for more details (a copy is included in the LICENSE file that
 * accompanied this code).
 *
 * You should have received a copy of the GNU General Public License version
 * 2 along with this work; if not, write to the Free Software Foundation,
 * Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301 USA.
 */


#include "jni.h"
#include "jni_util.h"
#include "java_lang_ProcessHandleImpl.h"
#include "java_lang_ProcessHandleImpl_Info.h"

#include "ProcessHandleImpl_unix.h"

#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/procfs.h>
#include <sys/stat.h>
#include <sys/types.h>

/*
 * Implementation of native ProcessHandleImpl functions for IRIX: the SVR4
 * /proc ioctl interface (PIOCPSINFO), as Solaris had before /proc/<pid>/psinfo.
 * See ProcessHandleImpl_unix.c for more details.
 */

void os_initNative(JNIEnv *env, jclass clazz) {}

/* PIOCPSINFO of pid into *info; 0 on success, -1 on error. */
static int getPsinfo(pid_t pid, prpsinfo_t *info) {
    char fn[32];
    int fd, ret;
    snprintf(fn, sizeof fn, "/proc/%d", (int)pid);
    fd = open(fn, O_RDONLY);
    if (fd < 0) {
        return -1;
    }
    ret = ioctl(fd, PIOCPSINFO, info);
    close(fd);
    return ret == 0 ? 0 : -1;
}

/*
 * Return the parent pid, the total (user + system) CPU time in nanoseconds and
 * the start time in milliseconds since the epoch.
 */
pid_t os_getParentPidAndTimings(JNIEnv *env, pid_t pid, jlong *total, jlong *start) {
    prpsinfo_t info;
    if (getPsinfo(pid, &info) < 0) {
        return -1;
    }
    *total = (jlong)info.pr_time.tv_sec * 1000000000 + info.pr_time.tv_nsec;
    *start = (jlong)info.pr_start.tv_sec * 1000 + info.pr_start.tv_nsec / 1000000;
    return info.pr_ppid;
}

/*
 * The executable, for Info.command(): IRIX's /proc has no link to it (Linux's
 * /proc/<pid>/exe), so use argv[0] from pr_psargs when it is an absolute path
 * to an executable file (it is for anything started by its full path, as the
 * JDK's launcher and ProcessBuilder with a full path are). NULL otherwise, or
 * if a pending exception.
 */
static jstring commandOf(JNIEnv *env, const char *prargs) {
    char path[PRARGSZ + 1];
    struct stat st;
    size_t n = strcspn(prargs, " ");
    if (prargs[0] != '/' || n == 0 || n > PRARGSZ) {
        return NULL;
    }
    memcpy(path, prargs, n);
    path[n] = '\0';
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) || access(path, X_OK) != 0) {
        return NULL;
    }
    return JNU_NewStringPlatform(env, path);
}

void os_getCmdlineAndUserInfo(JNIEnv *env, jobject jinfo, pid_t pid) {
    prpsinfo_t info;
    char prargs[PRARGSZ + 1];
    jstring cmdexe;

    if (getPsinfo(pid, &info) < 0) {
        unix_fillArgArray(env, jinfo, 0, NULL, NULL, NULL, NULL);
        return;
    }

    unix_getUserInfo(env, jinfo, info.pr_uid);

    /*
     * pr_psargs holds the first PRARGSZ (80) characters of the argument list
     * (arg[0] arg[1] ...); pr_fname the basename of the exec()ed path.
     */
    strncpy(prargs, info.pr_psargs, PRARGSZ);
    prargs[PRARGSZ] = '\0';
    if (prargs[0] == '\0') {
        strncpy(prargs, info.pr_fname, PRARGSZ);
        prargs[PRARGSZ] = '\0';
    }
    cmdexe = commandOf(env, prargs);
    JNU_CHECK_EXCEPTION(env);
    unix_fillArgArray(env, jinfo, 0, NULL, NULL, cmdexe,
                      prargs[0] == '\0' ? NULL : prargs);
}

/*
 * Return pids of active processes, and optionally parent pids and
 * start times for each process.
 * For a specific non-zero pid, only the direct children are returned.
 * If the pid is zero, all active processes are returned.
 * Reads /proc and accumulates any process following the rules above.
 * (From ProcessHandleImpl_linux.c: IRIX's /proc also has one entry per pid.)
 */
jint os_getChildren(JNIEnv *env, jlong jpid, jlongArray jarray,
                    jlongArray jparentArray, jlongArray jstimesArray) {
    DIR* dir;
    struct dirent* ptr;
    pid_t pid = (pid_t) jpid;
    jlong* pids = NULL;
    jlong* ppids = NULL;
    jlong* stimes = NULL;
    jsize parentArraySize = 0;
    jsize arraySize = 0;
    jsize stimesSize = 0;
    jsize count = 0;

    arraySize = (*env)->GetArrayLength(env, jarray);
    JNU_CHECK_EXCEPTION_RETURN(env, -1);
    if (jparentArray != NULL) {
        parentArraySize = (*env)->GetArrayLength(env, jparentArray);
        JNU_CHECK_EXCEPTION_RETURN(env, -1);

        if (arraySize != parentArraySize) {
            JNU_ThrowIllegalArgumentException(env, "array sizes not equal");
            return 0;
        }
    }
    if (jstimesArray != NULL) {
        stimesSize = (*env)->GetArrayLength(env, jstimesArray);
        JNU_CHECK_EXCEPTION_RETURN(env, -1);

        if (arraySize != stimesSize) {
            JNU_ThrowIllegalArgumentException(env, "array sizes not equal");
            return 0;
        }
    }

    /*
     * To locate the children we scan /proc looking for files that have a
     * position integer as a filename.
     */
    if ((dir = opendir("/proc")) == NULL) {
        JNU_ThrowByNameWithMessageAndLastError(env,
            "java/lang/RuntimeException", "Unable to open /proc");
        return -1;
    }

    do { // Block to break out of on Exception
        pids = (*env)->GetLongArrayElements(env, jarray, NULL);
        if (pids == NULL) {
            break;
        }
        if (jparentArray != NULL) {
            ppids  = (*env)->GetLongArrayElements(env, jparentArray, NULL);
            if (ppids == NULL) {
                break;
            }
        }
        if (jstimesArray != NULL) {
            stimes  = (*env)->GetLongArrayElements(env, jstimesArray, NULL);
            if (stimes == NULL) {
                break;
            }
        }

        while ((ptr = readdir(dir)) != NULL) {
            pid_t ppid = 0;
            jlong totalTime = 0L;
            jlong startTime = 0L;

            /* skip files that aren't numbers */
            pid_t childpid = (pid_t) atoi(ptr->d_name);
            if ((int) childpid <= 0) {
                continue;
            }

            // Get the parent pid, and start time
            ppid = os_getParentPidAndTimings(env, childpid, &totalTime, &startTime);
            if (ppid >= 0 && (pid == 0 || ppid == pid)) {
                if (count < arraySize) {
                    // Only store if it fits
                    pids[count] = (jlong) childpid;

                    if (ppids != NULL) {
                        // Store the parentPid
                        ppids[count] = (jlong) ppid;
                    }
                    if (stimes != NULL) {
                        // Store the process start time
                        stimes[count] = startTime;
                    }
                }
                count++; // Count to tabulate size needed
            }
        }
    } while (0);

    if (pids != NULL) {
        (*env)->ReleaseLongArrayElements(env, jarray, pids, 0);
    }
    if (ppids != NULL) {
        (*env)->ReleaseLongArrayElements(env, jparentArray, ppids, 0);
    }
    if (stimes != NULL) {
        (*env)->ReleaseLongArrayElements(env, jstimesArray, stimes, 0);
    }

    closedir(dir);
    // If more pids than array had size for; count will be greater than array size
    return count;
}

