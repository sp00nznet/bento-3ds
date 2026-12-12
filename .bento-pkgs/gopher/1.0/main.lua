-- gopher: a Gopher browser in its own window.
--   gopher [host[:port][/type/selector]]      (default gopher.floodgap.com)
-- Up/Down pick a link (Left/Right a page of them), A opens it, B goes back, g goes to an address, r reloads,
-- q quits. Text pages scroll with Up/Down and Left/Right.
local w = bento.window('Gopher', 320, 200)
local stack, page = {}, nil
local KIND = { ['0'] = 'TXT', ['1'] = 'DIR', ['7'] = 'ASK', h = 'WWW', ['9'] = 'BIN', g = 'GIF', I = 'IMG', ['8'] = 'TEL' }

local function parse_addr(s)
  s = s:gsub('^gopher://', '')
  local hostport, rest = s:match('^([^/]+)(.*)$')
  if not hostport then return nil end
  local host, port = hostport:match('^(.-):(%d+)$')
  host, port = host or hostport, tonumber(port) or 70
  local typ, sel = '1', ''
  if rest ~= '' and rest ~= '/' then typ, sel = rest:sub(2, 2), rest:sub(3) end
  return { host = host, port = port, type = typ, sel = sel }
end

local function fetch(a, query)
  w:status('connecting to ' .. a.host .. '...')
  local c, err = bento.tcp(a.host, a.port)
  if not c then return nil, err end
  c:send(a.sel .. (query and ('\t' .. query) or '') .. '\r\n')
  local parts, size = {}, 0
  while true do
    local d = c:recv(15000)
    if not d then break end   -- the server closed: that's the end of the page
    if d == '' then c:close() return nil, 'timed out' end
    parts[#parts + 1] = d
    size = size + #d
    w:status(('%s  %d KB'):format(a.host, size // 1024))
    if size > 2 * 1024 * 1024 then break end   -- a page this big isn't for reading here
  end
  c:close()
  return table.concat(parts)
end

local function show(p)
  w:clear()
  w:title('Gopher - ' .. p.host .. (p.sel ~= '' and p.sel or '/'))
  p.links = {}
  for _, l in ipairs(p.lines) do
    if l == '.' then break end
    if p.type == '1' then
      local t, disp, sel, host, port = l:match('^(.)([^\t]*)\t?([^\t]*)\t?([^\t]*)\t?(%d*)')
      if t == 'i' then w:add(disp)
      elseif t == '3' then w:add(disp, 'alert')
      elseif t then
        local usable = t == '0' or t == '1' or t == '7'
        local i = w:add((KIND[t] or '???') .. ' ' .. disp, usable and 'link' or 'dim')
        if usable then p.links[#p.links + 1] = { line = i, a = { host = host, port = tonumber(port) or 70, type = t, sel = sel } } end
      end
    else
      w:add(l)
    end
  end
  if #p.links > 0 then
    p.pick = p.pick or 1
    w:select(p.links[p.pick].line)
  else
    w:select(0)
    w:top(p.top or 1)
  end
  w:status(#p.links > 0 and (#p.links .. ' links   A open  B back  g go  q quit') or 'B back  g go  q quit')
end

local function open(a, push)
  local query
  if a.type == '7' then
    query = w:input('search: ')
    if not query then return end
  end
  local body, err = fetch(a, query)
  if not body then w:status('error: ' .. err) return end
  if push and page then stack[#stack + 1] = page end
  local lines = {}
  for l in (body .. '\n'):gmatch('([^\n]*)\n') do lines[#lines + 1] = l:gsub('\r$', '') end
  page = { host = a.host, port = a.port, type = a.type == '7' and '1' or a.type, sel = a.sel, lines = lines, a = a }
  show(page)
end

local start = parse_addr(arg[1] or 'gopher.floodgap.com')
if not start then error('gopher [host[:port][/type/selector]]', 0) end
open(start, false)
while true do
  local k = w:wait()
  if k == nil then break end   -- the window was closed
  if page and #page.links > 0 and (k == 'up' or k == 'down' or k == 'left' or k == 'right') then
    local step = (k == 'up' or k == 'left') and -1 or 1
    if k == 'left' or k == 'right' then step = step * 10 end
    page.pick = math.max(1, math.min(#page.links, page.pick + step))
    w:select(page.links[page.pick].line)
  elseif page and (k == 'up' or k == 'down' or k == 'left' or k == 'right') then
    local step = (k == 'up' and -1) or (k == 'down' and 1) or (k == 'left' and -(w:rows() - 2)) or (w:rows() - 2)
    page.top = math.max(1, math.min(w:count(), (page.top or 1) + step))
    w:top(page.top)
  elseif k == 'enter' and page and #page.links > 0 then
    open(page.links[page.pick].a, true)
  elseif k == 'back' and #stack > 0 then
    page = table.remove(stack)
    show(page)
  elseif k == 'g' then
    local s = w:input('go to: ', page and (page.host .. ':' .. page.port) or '')
    local a = s and parse_addr(s)
    if a then open(a, true) elseif s then w:status('not an address: ' .. s) end
  elseif k == 'r' and page then
    local keep = page.pick
    open(page.a, false)
    if page then page.pick = keep show(page) end
  elseif k == 'q' then
    w:close()
    break
  end
end
