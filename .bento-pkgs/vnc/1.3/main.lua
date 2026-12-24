-- vnc: see and drive another computer's screen (RFB 3.3 to 3.8; raw pixels; no password or a VNC password).
--   vnc host[:display | ::port] [password]      (display 0 is port 5900; asks for the password if it needs one)
-- The window shows a window-sized piece of the remote screen, 1:1; the pointer pans it at the edges.
-- Pointer mode: arrows move the pointer, A clicks, B right-clicks, Tab middle-clicks.
-- Ctrl+T switches to keys mode, where everything typed goes to the remote machine; Ctrl+T switches back.
local spec, password = arg[1], arg[2]
if not spec then error('vnc host[:display] [password]', 0) end
if bento.keep then bento.keep(spec) end   -- not the password: the session is a plain file on the card (0.9)
local host, port = spec:match('^(.-)::(%d+)$')
if host then port = tonumber(port)
else
  host, port = spec:match('^(.-):(%d+)$')
  if host then port = 5900 + tonumber(port) else host, port = spec, 5900 end
end

local w = bento.window('VNC - ' .. host, 400, 228)
local KEYSYM = { enter = 0xff0d, back = 0xff08, esc = 0xff1b, tab = 0xff09, left = 0xff51, up = 0xff52,
  right = 0xff53, down = 0xff54 }

local function main()
  w:status('connecting to ' .. host .. ':' .. port .. '...')
  local c, cerr = bento.tcp(host, port)
  if not c then error(cerr, 0) end
  local buf = ''
  local function need(n)
    while #buf < n do
      local d = c:recv()
      if not d then error('the connection closed', 0) end
      buf = buf .. d
    end
    local s = buf:sub(1, n)
    buf = buf:sub(n + 1)
    return s
  end
  local function u8() return need(1):byte() end
  local function u16() return (string.unpack('>I2', need(2))) end
  local function u32() return (string.unpack('>I4', need(4))) end

  -- the handshake
  local major, minor = need(12):match('^RFB (%d+)%.(%d+)\n$')
  if not major then error('not a VNC server', 0) end
  minor = tonumber(major) > 3 and 8 or tonumber(minor) >= 8 and 8 or tonumber(minor) >= 7 and 7 or 3
  c:send(('RFB 003.%03d\n'):format(minor))
  local sec
  if minor == 3 then sec = u32()
  else
    local n = u8()
    if n == 0 then error('refused: ' .. need(u32()), 0) end
    local types = need(n)
    sec = types:find('\1', 1, true) and 1 or types:find('\2', 1, true) and 2
    if not sec then error('the server wants a login BENTO does not know (it knows none and VNC password)', 0) end
    c:send(string.char(sec))
  end
  if sec == 0 then error('refused: ' .. need(u32()), 0) end
  if sec == 2 then
    local challenge = need(16)
    password = password or w:input('VNC password: ')
    if not password then error('no password', 0) end
    c:send(bento.vncauth(password, challenge))
  end
  if sec == 2 or minor == 8 then
    if u32() ~= 0 then error(minor == 8 and 'refused: ' .. need(u32()) or 'wrong password', 0) end   -- 3.8 says why
  end
  c:send('\1')   -- share the desktop with other viewers
  local fbw, fbh = u16(), u16()
  need(16)       -- the server's pixel format: we set our own
  local name = need(u32())
  -- 16-bit, little-endian, true colour 5-6-5: exactly what the canvas holds; raw pixels only
  c:send(string.pack('>BxxxBBBBI2I2I2BBBxxx', 0, 16, 16, 0, 1, 31, 63, 31, 11, 5, 0))
  c:send(string.pack('>BxI2i4', 2, 1, 0))
  w:title('VNC - ' .. name)

  local VW, VH = w:canvas(398, 200)
  local vx, vy, px, py, mode = 0, 0, VW // 2, VH // 2, 'pointer'
  local function status()
    w:status(('%dx%d at %d,%d  %s mode (Ctrl+T: %s)'):format(fbw, fbh, vx, vy, mode, mode == 'pointer' and 'keys' or 'pointer'))
  end
  local function request(incremental)
    c:send(string.pack('>BBI2I2I2I2', 3, incremental and 1 or 0, vx, vy, math.min(VW, fbw - vx), math.min(VH, fbh - vy)))
  end
  local function point(mask)
    c:send(string.pack('>BBI2I2', 5, mask, math.min(fbw - 1, vx + px), math.min(fbh - 1, vy + py)))
    w:pointer(px, py)
  end
  local function pan(dx, dy)   -- returns how far it moved
    local nx = math.max(0, math.min(math.max(0, fbw - VW), vx + dx))
    local ny = math.max(0, math.min(math.max(0, fbh - VH), vy + dy))
    local mx, my = nx - vx, ny - vy
    if mx ~= 0 or my ~= 0 then
      vx, vy = nx, ny
      w:fill(0, 0, VW, VH, 0)
      request(false)
      status()
    end
    return mx, my
  end
  local function key(sym)
    c:send(string.pack('>BBxxI4', 4, 1, sym))
    c:send(string.pack('>BBxxI4', 4, 0, sym))
  end

  status()
  w:pointer(px, py)
  request(false)
  while w:isopen() do
    local k = w:wait(1)
    if k == '^t' then
      mode = mode == 'pointer' and 'keys' or 'pointer'
      status()
    elseif k and mode == 'pointer' then
      local step = 8
      if k == 'left' then px = px - step elseif k == 'right' then px = px + step
      elseif k == 'up' then py = py - step elseif k == 'down' then py = py + step end
      if px < 0 then px = px - pan(-VW // 4, 0) elseif px >= VW then px = px - pan(VW // 4, 0) end
      if py < 0 then py = py - select(2, pan(0, -VH // 4)) elseif py >= VH then py = py - select(2, pan(0, VH // 4)) end
      px, py = math.max(0, math.min(VW - 1, px)), math.max(0, math.min(VH - 1, py))
      local button = (k == 'enter' and 1) or (k == 'back' and 4) or (k == 'tab' and 2)
      if button then point(button) point(0) else point(0) end
    elseif k and mode == 'keys' then
      local ctrl = k:match('^%^(%a)$')
      if ctrl then
        c:send(string.pack('>BBxxI4', 4, 1, 0xffe3))
        key(ctrl:byte())
        c:send(string.pack('>BBxxI4', 4, 0, 0xffe3))
      elseif KEYSYM[k] then key(KEYSYM[k])
      elseif #k == 1 then key(k:byte()) end
    end
    local d = c:recv(1)
    if not d then error('the connection closed', 0) end
    buf = buf .. d
    while #buf > 0 do   -- whole messages; a big update waits here (yielding) until it has all arrived
      local t = u8()
      if t == 0 then
        need(1)
        for _ = 1, u16() do
          local x, y, rw, rh, enc = string.unpack('>I2I2I2I2i4', need(12))
          if enc ~= 0 then error('the server sent encoding ' .. enc .. ', not raw', 0) end
          w:blit(x - vx, y - vy, rw, rh, need(rw * rh * 2))
        end
        request(true)
      elseif t == 1 then need(3) need(u16() * 6)   -- colour map: not used in true colour
      elseif t == 2 then                           -- bell
      elseif t == 3 then need(3) need(u32())        -- the server's clipboard
      else error('unknown message ' .. t .. ' from the server', 0) end
    end
  end
  c:close()
end

local ok, err = pcall(main)
if not ok and w:isopen() then w:status(tostring(err)) end
