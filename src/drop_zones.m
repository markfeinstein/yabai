enum zone_kind { ZONE_FLOAT, ZONE_TRACK, ZONE_STACK, ZONE_SWAP, ZONE_DISPLAY };
struct drag_zone {
    unsigned x,y,w,h,track;
    enum zone_kind kind;
    char name[64];
};
struct zone_set { int count; struct drag_zone zones[16]; };

static bool zone_can_transfer(uint64_t src, uint64_t dst, bool fullscreen)
{
    return dst && dst != src && !fullscreen;
}

static bool zone_can_swap(int source_count, int target_count, bool same_leaf)
{
    return same_leaf || (source_count == 1 && target_count == 1);
}

static bool zone_number(id value, unsigned max, unsigned *out)
{
    if (![value isKindOfClass:NSNumber.class] || CFGetTypeID((CFTypeRef)value) == CFBooleanGetTypeID()) return false;
    double n = [value doubleValue];
    if (!isfinite(n) || n < 0 || n > max || floor(n) != n) return false;
    *out = (unsigned)n;
    return true;
}

static bool zone_decode(const char *json, struct zone_set *out)
{
    if (!json || strlen(json) > 8192) return false;
    NSData *data = [NSData dataWithBytes:json length:strlen(json)];
    NSArray *rows = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
    if (![rows isKindOfClass:NSArray.class] || rows.count > 16) return false;
    struct zone_set next = {0};
    for (NSDictionary *row in rows) {
        if (![row isKindOfClass:NSDictionary.class] || row.count != 2) return false;
        NSArray *rect = row[@"rect"];
        struct drag_zone *z = &next.zones[next.count++];
        if (![rect isKindOfClass:NSArray.class] || rect.count != 4 ||
            !zone_number(rect[0],100,&z->x) || !zone_number(rect[1],100,&z->y) ||
            !zone_number(rect[2],100,&z->w) || !zone_number(rect[3],100,&z->h) ||
            !z->w || !z->h || z->x+z->w > 100 || z->y+z->h > 100) return false;
        if (row[@"float"]) {
            if (row[@"float"] != (id)kCFBooleanTrue) return false;
            z->kind = ZONE_FLOAT;
        } else if (row[@"track"]) {
            if (!zone_number(row[@"track"], 64, &z->track) || !z->track) return false;
            z->kind = ZONE_TRACK;
        } else {
            NSString *key = row[@"stack"] ? @"stack" : row[@"swap"] ? @"swap" : @"display";
            NSString *name = row[key];
            if (![name isKindOfClass:NSString.class] || !name.length || name.length > 63 ||
                [name rangeOfCharacterFromSet:[[NSCharacterSet characterSetWithCharactersInString:@"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-"] invertedSet]].location != NSNotFound) return false;
            strcpy(z->name, name.UTF8String);
            z->kind = row[@"stack"] ? ZONE_STACK : row[@"swap"] ? ZONE_SWAP : ZONE_DISPLAY;
        }
    }
    *out = next;
    return true;
}

static CGRect zone_rect(const struct drag_zone *z, CGRect frame)
{
    return CGRectMake(frame.origin.x + frame.size.width*z->x/100, frame.origin.y + frame.size.height*z->y/100,
                      frame.size.width*z->w/100, frame.size.height*z->h/100);
}

static int zone_at(const struct zone_set *set, CGRect frame, CGPoint point)
{
    for (int i = 0; i < set->count; ++i) if (CGRectContainsPoint(zone_rect(&set->zones[i], frame), point)) return i;
    return -1;
}
