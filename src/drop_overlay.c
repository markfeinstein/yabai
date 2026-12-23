// Event-loop owned. Each display has one non-interactive canvas, independent of
// persistent insertion markers. Scheduled frames carry only a generation number.
struct drop_canvas {
    struct window_node overlay;
    uint64_t sid;
    CGRect bounds;
};

static struct {
    struct drop_canvas canvas[2];
    struct drop_projection previous, current;
    uint64_t started;
    uint32_t generation;
    bool active, animating;
} drop_overlay;

static void drop_overlay_clear(void)
{
    for (int i = 0; i < 2; ++i) {
        struct drop_canvas *canvas = &drop_overlay.canvas[i];
        if (canvas->overlay.feedback_window.id) insert_feedback_release_resources(&canvas->overlay);
        canvas->bounds = CGRectZero;
    }
    drop_overlay.active = drop_overlay.animating = false;
    ++drop_overlay.generation;
}

static void drop_overlay_invalidate(struct view *view)
{
    if (!drop_overlay.active || !view) return;
    if (view->sid == drop_overlay.canvas[0].sid || view->sid == drop_overlay.canvas[1].sid) {
        drop_overlay_clear();
        g_mouse_state.preview_action = MOUSE_DROP_ACTION_NONE;
        g_mouse_state.preview_target = 0;
    }
}

static bool drop_canvas_prepare(struct drop_canvas *canvas, CGRect bounds, uint64_t sid)
{
    if (CGRectEqualToRect(canvas->bounds, bounds) && canvas->sid == sid) return true;
    if (canvas->overlay.feedback_window.id) insert_feedback_release_resources(&canvas->overlay);
    canvas->bounds = CGRectZero;
    canvas->sid = sid;
    if (CGRectIsEmpty(bounds)) return true;
#ifndef TESTS
    CFTypeRef region = NULL;
    if (insert_feedback_new_region(&bounds, &region) != kCGErrorSuccess || !region) return false;
    bool ok = insert_feedback_create(&canvas->overlay, region, true);
    if (ok) ok = insert_feedback_set_shape(g_connection, canvas->overlay.feedback_window.id,
                                            0, 0, region) == kCGErrorSuccess;
    CFRelease(region);
    if (!ok || !sid) return false;
    // The dragged window need not be focused or on this Space. Put each
    // canvas above normal and floating tiles on its own display.
    uint32_t id = canvas->overlay.feedback_window.id;
    CFArrayRef ids = cfarray_of_cfnumbers(&id, sizeof(id), 1, kCFNumberSInt32Type);
    if (!ids) return false;
    SLSMoveWindowsToManagedSpace(g_connection, ids, sid);
    CFRelease(ids);
    if (insert_feedback_order_window(g_connection, id, 1, 0) != kCGErrorSuccess) return false;
#endif
    canvas->bounds = bounds;
    return true;
}

static CGRect drop_interpolate(CGRect from, CGRect to, double fraction)
{
    if (fraction >= 1 || CGRectIsEmpty(from)) return to;
    double t = 1 - pow(1 - fmax(0, fraction), 3);
    return CGRectMake(from.origin.x + t * (to.origin.x - from.origin.x),
                      from.origin.y + t * (to.origin.y - from.origin.y),
                      from.size.width + t * (to.size.width - from.size.width),
                      from.size.height + t * (to.size.height - from.size.height));
}

static void drop_icon(CGContextRef ctx, CGRect frame, enum mouse_drop_action action)
{
    if (fmin(frame.size.width, frame.size.height) < 48) return;
    CGContextSaveGState(ctx);
    CGContextTranslateCTM(ctx, CGRectGetMidX(frame), CGRectGetMidY(frame));
    CGContextSetRGBFillColor(ctx, 0, 0, 0, 0.72);
    CGContextFillEllipseInRect(ctx, CGRectMake(-18, -18, 36, 36));
    CGContextSetRGBStrokeColor(ctx, 1, 1, 1, 1);
    CGContextSetLineWidth(ctx, 2);
    CGContextSetLineCap(ctx, kCGLineCapRound);
    CGContextSetLineJoin(ctx, kCGLineJoinRound);
    if (action == MOUSE_DROP_ACTION_SWAP) {
        for (int i = 0; i < 2; ++i) {
            CGContextMoveToPoint(ctx, -9, 4);
            CGContextAddLineToPoint(ctx, 9, 4);
            CGContextAddLineToPoint(ctx, 5, 8);
            CGContextStrokePath(ctx);
            CGContextRotateCTM(ctx, M_PI);
        }
    } else if (action == MOUSE_DROP_ACTION_STACK) {
        CGContextStrokeRect(ctx, CGRectMake(-9, -4, 13, 13));
        CGContextStrokeRect(ctx, CGRectMake(-4, -9, 13, 13));
    } else if (action == MOUSE_DROP_ACTION_NONE) {
        CGContextStrokeRect(ctx, CGRectMake(-10, -5, 20, 13));
        CGContextMoveToPoint(ctx, -5, -9);
        CGContextAddLineToPoint(ctx, 5, -9);
        CGContextStrokePath(ctx);
    } else {
        if (action == MOUSE_DROP_ACTION_WARP_TOP || action == MOUSE_DROP_ACTION_WARP_BOTTOM)
            CGContextRotateCTM(ctx, M_PI_2);
        CGContextStrokeRect(ctx, CGRectMake(-10, -8, 20, 16));
        CGContextMoveToPoint(ctx, 0, -8);
        CGContextAddLineToPoint(ctx, 0, 8);
        CGContextStrokePath(ctx);
    }
    CGContextRestoreGState(ctx);
}

static void drop_draw_rect(struct drop_canvas *canvas, CGRect rect, bool primary)
{
    if (!CGRectIntersectsRect(canvas->bounds, rect)) return;
    CGContextRef ctx = canvas->overlay.feedback_window.context;
    CGRect local = CGRectMake(rect.origin.x - canvas->bounds.origin.x,
                              CGRectGetMaxY(canvas->bounds) - CGRectGetMaxY(rect),
                              rect.size.width, rect.size.height);
    struct insert_feedback_geometry geometry = insert_feedback_geometry_make(local,
        primary ? g_window_manager.insert_feedback_width : 1.5f, g_window_manager.insert_feedback_radius);
    CGPathRef path = CGPathCreateWithRoundedRect(geometry.stroke_rect, geometry.corner_radius_x, geometry.corner_radius_y, NULL);
    if (!path) return;
    __auto_type color = g_window_manager.insert_feedback_color;
    CGContextSetRGBStrokeColor(ctx, color.r, color.g, color.b, color.a * (primary ? 1 : 0.55));
    CGContextSetRGBFillColor(ctx, color.r, color.g, color.b, color.a * 0.20);
    CGContextSetLineWidth(ctx, geometry.stroke_width);
    CGContextAddPath(ctx, path);
    CGContextDrawPath(ctx, primary ? kCGPathFillStroke : kCGPathStroke);
    CGPathRelease(path);
    if (primary && color.a > 0) drop_icon(ctx, local, drop_overlay.current.action);
}

static struct drop_projection drop_sample(double fraction)
{
    struct drop_projection sample = drop_overlay.current;
    const struct drop_projection *old = &drop_overlay.previous;
    sample.destination = drop_interpolate(old->destination, sample.destination, fraction);
    for (int i = 0; i < sample.count && fraction < 1; ++i) {
        for (int j = 0; j < old->count; ++j) {
            if (sample.affected[i].id != old->affected[j].id) continue;
            sample.affected[i].frame = drop_interpolate(old->affected[j].frame, sample.affected[i].frame, fraction);
            break;
        }
    }
    return sample;
}

static double drop_progress(uint64_t now)
{
    if (!drop_overlay.animating || accessibility_preferences_snapshot().reduce_motion) return 1;
    return fmin(1, os_timer_elapsed_milliseconds(drop_overlay.started, now) / 95.0);
}

static void drop_overlay_tick(uint32_t generation)
{
    if (!drop_overlay.active || generation != drop_overlay.generation) return;
    double fraction = drop_progress(read_os_timer());
    struct drop_projection frame = drop_sample(fraction);
    for (int i = 0; i < 2; ++i) {
        struct drop_canvas *canvas = &drop_overlay.canvas[i];
        CGContextRef ctx = canvas->overlay.feedback_window.context;
        if (!ctx) continue;
        CGContextClearRect(ctx, (CGRect) { CGPointZero, canvas->bounds.size });
        for (int j = 0; j < frame.count; ++j) drop_draw_rect(canvas, frame.affected[j].frame, false);
        drop_draw_rect(canvas, frame.destination, true);
        CGContextFlush(ctx);
    }
    drop_overlay.animating = fraction < 1;
#ifndef TESTS
    if (drop_overlay.animating) {
        uint64_t loop = event_loop_generation_snapshot(&g_event_loop);
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 16 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
            (void) event_loop_try_post_generation(&g_event_loop, loop, DROP_PREVIEW_TICK,
                                                  (void *)(uintptr_t) generation, 0);
        });
    }
#endif
}

static bool drop_overlay_show(struct view *src, struct view *dst,
                              const struct drop_projection *plan)
{
    CGRect bounds = CGRectUnion(drop_rect(dst->root), plan->destination);
    CGRect source = CGRectZero;
    for (int i = 0; i < plan->count; ++i) {
        CGRect rect = plan->affected[i].frame;
        if (src != dst && CGRectIntersectsRect(drop_rect(src->root), rect)) source = drop_rect(src->root);
        else bounds = CGRectUnion(bounds, rect);
    }
    bool same = drop_overlay.active && dst->sid == drop_overlay.canvas[0].sid &&
                src->sid == drop_overlay.canvas[1].sid && CGRectEqualToRect(bounds, drop_overlay.canvas[0].bounds) &&
                CGRectEqualToRect(source, drop_overlay.canvas[1].bounds);
    // Compare fields, not struct padding: restarting on every motion would
    // keep the animation from reaching its destination.
    const struct drop_projection *old = &drop_overlay.current;
    if (same && old->action == plan->action && old->count == plan->count &&
        CGRectEqualToRect(old->destination, plan->destination)) {
        int i = 0;
        while (i < plan->count && old->affected[i].id == plan->affected[i].id &&
               CGRectEqualToRect(old->affected[i].frame, plan->affected[i].frame)) ++i;
        if (i == plan->count) return true;
    }
    if (!drop_canvas_prepare(&drop_overlay.canvas[0], bounds, dst->sid) ||
        !drop_canvas_prepare(&drop_overlay.canvas[1], source, src->sid)) {
        drop_overlay_clear();
        return false;
    }
    uint64_t now = read_os_timer();
    drop_overlay.previous = same ? drop_sample(drop_progress(now)) : *plan;
    drop_overlay.current = *plan;
    drop_overlay.active = true;
    drop_overlay.animating = same;
    drop_overlay.started = now;
    drop_overlay_tick(++drop_overlay.generation);
    return true;
}
