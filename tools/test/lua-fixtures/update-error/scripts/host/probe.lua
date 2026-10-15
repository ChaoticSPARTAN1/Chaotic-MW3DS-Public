return {
    engineHandlers = {
        onUpdate = function(dt)
            if dt > 0 then error('host control runtime failure') end
        end,
    },
}
