local core = require('openmw.core')
local hasSelf = pcall(require, 'openmw.self')
local context = hasSelf and 'player' or 'global'
local updated = false
return {
    engineHandlers = {
        onInit = function()
            assert(type(core.getGameTime()) == 'number')
            print('host control ' .. context .. ' init')
        end,
        onUpdate = function(dt)
            assert(dt >= 0)
            if dt > 0 and not updated then
                updated = true
                print('host control ' .. context .. ' update')
            end
        end,
    },
}
