#include <CommonCrypto/CommonDigest.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#define PALETTE_RECENT_LIMIT 12U

static int palette_open_subpath_nofollow(int rootfd, const char *const *parts, size_t count)
{
    int dirfd = rootfd;
    for (size_t i = 0; i < count; ++i) {
        int next = openat(dirfd, parts[i], O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (dirfd != rootfd) close(dirfd);
        if (next < 0) return -1;
        dirfd = next;
    }
    return dirfd;
}

static int palette_recent_lock_acquire(void)
{
    const char *home = NSHomeDirectory().fileSystemRepresentation;
    if (!home || !*home) return -1;
    int homefd = open(home, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (homefd < 0) return -1;
    static const char *const parts[] = {"Library", "Caches"};
    int cachesfd = palette_open_subpath_nofollow(homefd, parts, 2);
    close(homefd);
    if (cachesfd < 0) return -1;
    int fd = openat(cachesfd, "com.markfeinstein.yabai.palette.recents.lock",
                    O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
    close(cachesfd);
    if (fd < 0) return -1;
    struct stat info;
    if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_uid != getuid()) {
        close(fd);
        return -1;
    }
    while (flock(fd, LOCK_EX) != 0) {
        if (errno != EINTR) { close(fd); return -1; }
    }
    return fd;
}

static void palette_recent_lock_release(int fd)
{
    if (fd < 0) return;
    (void) flock(fd, LOCK_UN);
    close(fd);
}

static NSUserDefaults *palette_recent_store(void)
{
    return [[[NSUserDefaults alloc] initWithSuiteName:@"com.markfeinstein.yabai.palette"] autorelease];
}

static NSArray *palette_recent_entries(void)
{
    NSArray *raw = palette_array([palette_recent_store() objectForKey:@"recentSelections"]);
    NSMutableArray *entries = [NSMutableArray array];
    for (id value in raw) {
        NSArray *row = palette_array(value);
        if (row.count != 2 || ![@[@"window", @"space", @"tab"] containsObject:row[0]] ||
            palette_string(row[1]).length != (CC_SHA256_DIGEST_LENGTH * 2)) continue;
        [entries addObject:row];
        if (entries.count >= PALETTE_RECENT_LIMIT) break;
    }
    return entries;
}

static NSArray *palette_recent_entry_for(NSString *kind, NSArray *ref)
{
    if (!kind || !ref) return nil;
    if ([kind isEqual:@"summon"]) kind = @"window";
    if ([kind isEqual:@"send"]) kind = @"space";
    if ([kind isEqual:@"tab"]) {
        if (!palette_valid_tab_ref(ref)) return nil;
    } else if ([kind isEqual:@"window"] || [kind isEqual:@"space"]) {
        if (!palette_valid_ref(ref, [kind isEqual:@"window"])) return nil;
        if ([kind isEqual:@"space"]) {
            // Ignore Mission Control's index (which can change) and prefer a
            // Space UUID so a still-existing named Desktop survives relogin.
            ref = [ref[2] length] ? @[ref[2]] : @[ref[0]];
        }
    } else return nil;

    NSData *data = [NSJSONSerialization dataWithJSONObject:@[kind, ref] options:0 error:NULL];
    if (!data.length || data.length > UINT32_MAX) return nil;
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(data.bytes, (CC_LONG)data.length, digest);
    NSMutableString *key = [NSMutableString stringWithCapacity:CC_SHA256_DIGEST_LENGTH * 2];
    for (size_t i = 0; i < sizeof(digest); ++i) [key appendFormat:@"%02x", (unsigned int)digest[i]];
    return @[kind, key];
}

static NSArray *palette_recent_entry(NSString *token)
{
    NSArray *selection = palette_decode_selection(token);
    if (selection.count < 2) return nil;
    return palette_recent_entry_for(palette_string(selection[0]), palette_array(selection[1]));
}

static void palette_record_recent(NSString *token)
{
    NSArray *entry = palette_recent_entry(token);
    if (!entry) return;
    int lockfd = palette_recent_lock_acquire();
    NSMutableArray *entries = [NSMutableArray arrayWithObject:entry];
    for (NSArray *older in palette_recent_entries()) {
        if (![older isEqual:entry]) [entries addObject:older];
        if (entries.count >= PALETTE_RECENT_LIMIT) break;
    }
    NSUserDefaults *prefs = palette_recent_store();
    [prefs setObject:entries forKey:@"recentSelections"];
    [prefs synchronize];
    palette_recent_lock_release(lockfd);
}

static BOOL palette_has_recent_tab(NSArray *entries)
{
    for (NSArray *entry in entries) if ([entry[0] isEqual:@"tab"]) return YES;
    return NO;
}

static NSArray *palette_filter_stale_tab_recents(NSArray *entries, NSArray *liveTabs)
{
    if (!palette_has_recent_tab(entries)) return entries;
    NSMutableSet *liveKeys = [NSMutableSet set];
    for (id raw in liveTabs) {
        NSDictionary *tab = palette_dictionary(raw);
        NSArray *ref = palette_array(tab[@"ref"]);
        if (!ref) continue;
        NSArray *entry = palette_recent_entry_for(@"tab", ref);
        if (entry) [liveKeys addObject:entry];
    }
    NSMutableArray *kept = [NSMutableArray arrayWithCapacity:entries.count];
    for (NSArray *entry in entries) {
        if (![entry[0] isEqual:@"tab"] || [liveKeys containsObject:entry]) [kept addObject:entry];
    }
    return kept;
}

static void palette_prune_stale_tab_recents(NSArray *liveTabs)
{
    int lockfd = palette_recent_lock_acquire();
    NSArray *entries = palette_recent_entries();
    NSArray *kept = palette_filter_stale_tab_recents(entries, liveTabs);
    if (kept.count != entries.count) {
        NSUserDefaults *prefs = palette_recent_store();
        [prefs setObject:kept forKey:@"recentSelections"];
        [prefs synchronize];
    }
    palette_recent_lock_release(lockfd);
}
