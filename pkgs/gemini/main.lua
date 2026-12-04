-- gemini: a Gemini browser in its own window.
--   gemini [url]       (default gemini://geminiprotocol.net/)
-- Up/Down pick a link (Left/Right ten at a time), A opens it, B goes back, g goes to an address, r reloads, q quits.
-- Servers are trusted on first use: a site's certificate fingerprint is kept in APP.data/known_hosts, and if it
-- changes later the browser stops and asks before going on.
local w = bento.window('Gemini', 320, 200)
local KNOWN = APP.data .. '/known_hosts'
local stack, page = {}, nil

-- ---- trust on first use
local known = {}
do
  local f = io.open(KNOWN)
  if f then   -- CRLF too (a file edited on a PC): a pin that fails to parse would quietly trust a new certificate
    for l in f:lines() do local h, fp = l:match('^(%S+) (%x+)%s*$') if h then known[h] = fp end end
    f:close()
  end
end
local function save_known()
  local o = io.open(KNOWN .. '.tmp', 'w')
  if not o then return end
  for h, fp in pairs(known) do o:write(h, ' ', fp, '\n') end
  o:close()
  os.remove(KNOWN)
  os.rename(KNOWN .. '.tmp', KNOWN)
end

local function trusted(hostport, fp)
  if not fp then return false, 'no certificate' end
  if not known[hostport] then
    known[hostport] = fp
    save_known()
    w:status('first visit: remembered ' .. hostport .. "'s certificate")
    return true
  end
  if known[hostport] == fp then return true end
  local ans = w:input(('%s has a NEW certificate. Type yes to trust it: '):format(hostport))
  if ans == 'yes' then known[hostport] = fp save_known() return true end
  return false, 'certificate changed; not trusted'
end

-- ---- URLs
local function split(url)   -- gemini://host[:port]/path -> host, port, path
  local host, port, path = url:match('^gemini://([^/:]+):?(%d*)(.*)$')
  if not host then return nil end
  return host, tonumber(port) or 1965, path ~= '' and path or '/'
end

local function resolve(base, ref)   -- a link against the page it is on
  if ref:match('^%a[%w+.-]*:') then return ref end
  local scheme_host = base:match('^(%a[%w+.-]*://[^/]*)')
  if ref:sub(1, 2) == '//' then return 'gemini:' .. ref end
  local path
  if ref:sub(1, 1) == '/' then path = ref
  else path = (base:match('^%a[%w+.-]*://[^/]*(/.*)$') or '/'):gsub('[^/]*$', '') .. ref end
  local query = path:match('(%?.*)$') or ''
  path = path:gsub('%?.*$', '')
  local out = {}
  for seg in path:gmatch('[^/]+') do
    if seg == '..' then out[#out] = nil elseif seg ~= '.' then out[#out + 1] = seg end
  end
  return scheme_host .. '/' .. table.concat(out, '/') .. (path:sub(-1) == '/' and #out > 0 and '/' or '') .. query
end

local function urlencode(s) return (s:gsub('[^%w%-_.~]', function(c) return ('%%%02X'):format(c:byte()) end)) end

-- ---- fetching
local function request(url)
  local host, port = split(url)
  if not host then return nil, 'not a gemini:// address: ' .. url end
  w:status('connecting to ' .. host .. '...')
  local c, err = bento.tls(host, port)
  if not c then return nil, err end
  local hostport = port == 1965 and host or host .. ':' .. port
  local ok, why = trusted(hostport, c:fingerprint())
  if not ok then c:close() return nil, why end
  c:send(url .. '\r\n')
  local parts, size = {}, 0
  while true do
    local d = c:recv(20000)
    if not d then break end
    if d == '' then c:close() return nil, 'timed out' end
    parts[#parts + 1] = d
    size = size + #d
    w:status(('%s  %d KB'):format(host, size // 1024))
    if size > 4 * 1024 * 1024 then break end
  end
  c:close()
  local body = table.concat(parts)
  local status, meta, rest = body:match('^(%d%d)[ \t]*([^\r\n]*)\r?\n(.*)$')
  if not status then return nil, 'not a Gemini answer' end
  return tonumber(status), meta, rest
end

-- ---- showing a page
local function render(p)
  w:clear()
  w:title('Gemini - ' .. p.url:gsub('^gemini://', ''))
  p.links = {}
  if p.gemtext then
    local pre = false
    for l in (p.body .. '\n'):gmatch('([^\n]*)\n') do
      l = l:gsub('\r$', '')
      if l:sub(1, 3) == '```' then pre = not pre
      elseif pre then w:add(l, 'dim')
      elseif l:sub(1, 2) == '=>' then
        local ref, label = l:match('^=>%s*(%S+)%s*(.*)$')
        if ref then
          local url = resolve(p.url, ref)
          local gem = url:match('^gemini://') ~= nil
          local i = w:add((gem and '> ' or '~ ') .. (label ~= '' and label or ref), gem and 'link' or 'dim')
          p.links[#p.links + 1] = { line = i, url = url }
        end
      elseif l:match('^#') then w:add((l:gsub('^#+%s*', '')), 'title')
      elseif l:sub(1, 2) == '* ' then w:add('- ' .. l:sub(3))
      elseif l:sub(1, 1) == '>' then w:add('| ' .. l:sub(2):gsub('^%s+', ''), 'dim')
      else w:add(l) end
    end
  else
    for l in (p.body .. '\n'):gmatch('([^\n]*)\n') do w:add((l:gsub('\r$', ''))) end
  end
  if #p.links > 0 then p.pick = p.pick or 1 w:select(p.links[p.pick].line)
  else w:select(0) w:top(p.top or 1) end
  w:status((#p.links > 0 and (#p.links .. ' links   ') or '') .. 'A open  B back  g go  q quit')
end

local function open(url, push)
  for _ = 1, 5 do   -- redirects, at most five
    local status, meta, body = request(url)
    if not status then w:status('error: ' .. meta) return end
    if status >= 10 and status < 20 then   -- the server asks for input
      local ans = w:input((meta ~= '' and meta or 'input') .. ': ')
      if not ans then w:status('') return end
      url = url:gsub('%?.*$', '') .. '?' .. urlencode(ans)
    elseif status >= 30 and status < 40 then
      url = resolve(url, meta)
    elseif status >= 20 and status < 30 then
      if push and page then stack[#stack + 1] = page end
      local mime = meta ~= '' and meta or 'text/gemini'
      if not mime:match('^text/') then
        body = ('(%s, %d bytes: not shown here)'):format(mime, #body)
      end
      page = { url = url, body = body, gemtext = mime:match('^text/gemini') ~= nil }
      render(page)
      return
    else
      w:status(('%d %s'):format(status, meta))
      return
    end
  end
  w:status('too many redirects')
end

open(arg[1] or 'gemini://geminiprotocol.net/', false)
while true do
  local k = w:wait()
  if k == nil then break end
  local links = page and page.links or {}
  if #links > 0 and (k == 'up' or k == 'down' or k == 'left' or k == 'right') then
    local step = (k == 'up' and -1) or (k == 'down' and 1) or (k == 'left' and -10) or 10
    page.pick = math.max(1, math.min(#links, page.pick + step))
    w:select(links[page.pick].line)
  elseif page and (k == 'up' or k == 'down' or k == 'left' or k == 'right') then
    local step = (k == 'up' and -1) or (k == 'down' and 1) or (k == 'left' and -(w:rows() - 2)) or (w:rows() - 2)
    page.top = math.max(1, math.min(w:count(), (page.top or 1) + step))
    w:top(page.top)
  elseif k == 'enter' and #links > 0 then
    local url = links[page.pick].url
    if url:match('^gemini://') then open(url, true)
    elseif url:match('^gopher://') then
      local g = io.open(APP.dir .. '/../gopher/main.lua')
      if g then g:close() bento.start('gopher ' .. url:gsub('^gopher://', ''))
      else w:status('gopher links need the gopher package: pkg install gopher') end
    else w:status("can't open that here: " .. url) end
  elseif k == 'back' and #stack > 0 then
    page = table.remove(stack)
    render(page)
  elseif k == 'g' then
    local s = w:input('go to: ', page and page.url or 'gemini://')
    if s then open(s:match('://') and s or 'gemini://' .. s, true) end
  elseif k == 'r' and page then
    open(page.url, false)
  elseif k == 'q' then
    w:close()
    break
  end
end
