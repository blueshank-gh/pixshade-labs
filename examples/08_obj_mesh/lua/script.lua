function evaluate(ctx)
    local t = ctx.time
    return {
        x = 0.5 + 0.5 * math.sin(t),
        y = 0.5 + 0.5 * math.cos(t),
        z = 0.5,
        w = 1.0,
    }
end



