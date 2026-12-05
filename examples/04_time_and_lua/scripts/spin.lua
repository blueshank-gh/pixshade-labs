function evaluate(ctx)
    local spin = ctx.time * 0.8
    return {
        x = 0.5 + 0.5 * math.sin(spin),
        y = 0.5 + 0.5 * math.cos(spin * 0.7),
        z = 0.5 + 0.5 * math.sin(spin * 1.7),
        w = 0.5 + 0.5 * math.sin(spin * 2.3),
    }
end
