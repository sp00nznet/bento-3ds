-- nedflix: watch the Nedflix library over the home network (New 3DS / New 2DS XL: it needs the video decoder).
--   nedflix                      start it; BENTO closes, and comes back when you quit Nedflix (START)
--   nedflix server:port token    first save sdmc:/3ds/nedflix.cfg (the server's LAN_TOKEN), then start it
-- Nedflix is its own program (nedflix.3dsx, in this package), started through Luma3DS's loader.
local CFG = 'sdmc:/3ds/nedflix.cfg'
if arg[1] then
  if not arg[2] then error('nedflix server:port token', 0) end
  local f = assert(io.open(CFG, 'w'))
  f:write('server=' .. arg[1] .. '\ntoken=' .. arg[2] .. '\n')
  f:close()
  print('saved ' .. CFG)
end
local f = io.open(CFG)
if not f then error('no ' .. CFG .. ' yet: nedflix server:port token', 0) end
f:close()
print('starting Nedflix ...')
bento.launch(APP.dir .. '/nedflix.3dsx', true)
