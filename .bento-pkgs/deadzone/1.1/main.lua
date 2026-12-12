-- deadzone: podcasts, kept on the SD card. Deadzone for the 3DS: nothing waits on the network but a refresh, so
-- the library, the episodes and playing what's downloaded all work with no signal.
--   deadzone [folder]      (default: sdmc:/podcasts)
-- Feeds are the URLs in <folder>/feeds.txt, one a line (an OPML file saved as feeds.txt works too); a adds one.
-- Each show is a folder of its own, <folder>/<show>/, and an episode is downloaded when its file is in there. Audio
-- you copy into a show's folder is matched to the feed's episodes by title; what doesn't match is listed anyway.
-- Library: A opens a show, u fetches every feed, a adds a feed.
-- A show: A plays (from where you were) or downloads, d deletes (twice) or stops a download, x marks played,
-- u fetches the feed, B back. Left/Right jump 15 s back / 30 s on, space pauses, q closes.
local M = bento.music
local ROOT = bento.abs(arg[1] or 'sdmc:/podcasts'):gsub('/$', '')
local FEEDS = ROOT .. '/feeds.txt'
local w = bento.window('Deadzone', 400, 228)
if not bento.isdir(ROOT) then bento.mkdir(ROOT) end

local PLAYABLE = { mp3 = true, ogg = true }
local function clock(s) s = math.floor(s or 0) return s >= 3600 and ('%d:%02d:%02d'):format(s // 3600, s // 60 % 60, s % 60) or ('%d:%02d'):format(s // 60, s % 60) end
local function compact(s) return s:lower():gsub('[^%w]', '') end
local function read(p) local f = io.open(p) if not f then return nil end local s = f:read('a') f:close() return s end
local function natural(s) return s:lower():gsub('%d+', function(d) return ('%012d'):format(tonumber(d)) end) end

-- ---- where you are in each episode (by its file): path \t seconds \t played
local PLACES = APP.data .. '/places'
local places = {}
for l in (read(PLACES) or ''):gmatch('[^\r\n]+') do
  local p, s, done = l:match('^(.-)\t(%S+)\t(%S+)$')
  if p then places[p] = { pos = tonumber(s) or 0, played = done == '1' } end
end
local dirty = false
local function save_places()
  if not dirty then return end
  local o = io.open(PLACES .. '.tmp', 'w')
  if not o then return end
  for p, v in pairs(places) do
    if v.pos > 0 or v.played then o:write(p, '\t', math.floor(v.pos), '\t', v.played and 1 or 0, '\n') end
  end
  o:close()
  os.remove(PLACES)
  os.rename(PLACES .. '.tmp', PLACES)
  dirty = false
end
local function place(p) places[p] = places[p] or { pos = 0, played = false } return places[p] end

-- ---- feeds: XML from a stranger, read with patterns. Only what a list needs is kept, in <show>/.feed.tsv:
-- a first line "#url \t title", then date \t length \t ext \t bytes \t url \t title, newest first.
local ENT = { amp = '&', lt = '<', gt = '>', quot = '"', apos = "'", nbsp = ' ' }
local function text(s)
  s = s:gsub('<!%[CDATA%[(.-)%]%]>', '%1'):gsub('<[^>]*>', '')
  s = s:gsub('&(#?)(%w+);', function(hash, v)
    if hash == '#' then
      local n = v:match('^[xX]') and tonumber(v:sub(2), 16) or tonumber(v)
      return n and n < 0x110000 and utf8.char(n) or ''
    end
    return ENT[v] or ''
  end)
  return (s:gsub('%s+', ' '):gsub('^ ', ''):gsub(' $', ''))
end
-- plain finds, not patterns: they run in C, and a feed is megabytes of show notes to step over.
-- ponytail: a 2 MB feed still takes ~9 s (scripts get 8 ms a frame); the desktop goes on meanwhile. Parse in C if it grates.
local function open_tag(s, name, from)   -- where <name> or <name ...> starts, and where its text starts
  local a = s:find('<' .. name, from, true)
  while a do
    local c = s:byte(a + #name + 1)
    if c == 62 or c == 32 or c == 9 or c == 10 or c == 13 or c == 47 then local g = s:find('>', a, true) return a, g and g + 1 end
    a = s:find('<' .. name, a + 1, true)
  end
end
local function tag(s, name)
  local _, b = open_tag(s, name, 1)
  local e = b and s:find('</' .. name .. '>', b, true)
  return e and s:sub(b, e - 1)
end
local MONTH = { jan = 1, feb = 2, mar = 3, apr = 4, may = 5, jun = 6, jul = 7, aug = 8, sep = 9, oct = 10, nov = 11, dec = 12 }
local function date(s)   -- RFC 822 ("Fri, 4 Dec 2026 19:35:22 GMT") to 2026-12-04; '' if it isn't one
  local d, m, y = (s or ''):match('(%d%d?)%s+(%a%a%a)%a*%s+(%d%d%d%d)')
  m = m and MONTH[m:lower()]
  return m and ('%s-%02d-%02d'):format(y, m, tonumber(d)) or ''
end
local function seconds(s)   -- itunes:duration: "1:02:03", "62:03" or "3723"
  local n = 0
  for part in (s or ''):gmatch('%d+') do n = n * 60 + tonumber(part) end
  return n
end
local function filename(s)   -- safe on FAT: no \/:*?"<>|, no control characters, not too long
  s = s:gsub('[%c\\/:%*%?"<>|]', ''):gsub('%s+', ' ')
  if #s > 100 then s = s:sub(1, 100):gsub('[\128-\191]*$', ''):gsub('[\192-\255]$', '') end
  return (s:gsub('^[ .]+', ''):gsub('[ .]+$', ''))
end

local function parse(xml)   -- -> title, { {date, len, ext, bytes, url, title}, ... } newest first
  local first = open_tag(xml, 'item', 1)
  local head = xml:sub(1, first or #xml)
  local items = {}
  local at = first
  while at do
    local _, b = open_tag(xml, 'item', at)
    local e = b and xml:find('</item>', b, true)
    if not e then break end
    local it = xml:sub(b, e - 1)
    at = open_tag(xml, 'item', e)
    local ea, eb = open_tag(it, 'enclosure', 1)
    local enc = ea and it:sub(ea, eb - 1)
    local url = enc and enc:match('url%s*=%s*["\'](.-)["\']')
    if url then
      url = url:gsub('&amp;', '&')
      local typ = (enc:match('type%s*=%s*["\'](.-)["\']') or ''):lower()
      local ext = typ:match('mpeg') and 'mp3' or typ:match('ogg') and 'ogg' or (url:match('%.(%w+)[?#]') or url:match('%.(%w+)$') or 'mp3'):lower()
      items[#items + 1] = { date = date(tag(it, 'pubDate')), len = seconds(tag(it, 'itunes:duration')), ext = ext,
        bytes = tonumber(enc:match('length%s*=%s*["\'](%d+)')) or 0, url = url, title = text(tag(it, 'title') or '(no title)'), n = #items }
    end
  end
  table.sort(items, function(a, b) if a.date ~= b.date then return a.date > b.date end return a.n < b.n end)
  return text(tag(head, 'title') or 'Untitled'), items
end

-- ---- the library: the feeds and the folders
local shows, by_url = {}, {}   -- { folder, title, url }
local function feed_urls()
  local s, urls = read(FEEDS) or '', {}
  if s:match('xmlUrl') then for u in s:gmatch('xmlUrl%s*=%s*"(.-)"') do urls[#urls + 1] = u:gsub('&amp;', '&') end
  else for l in s:gmatch('[^\r\n]+') do local u = not l:match('^%s*#') and l:match('(https?://%S+)') if u then urls[#urls + 1] = u end end end
  return urls
end

local function scan()
  shows, by_url = {}, {}
  for _, n in ipairs(bento.dir(ROOT) or {}) do
    if n:sub(-1) == '/' and n:sub(1, 1) ~= '.' then
      local f = ROOT .. '/' .. n:sub(1, -2)
      local first = (read(f .. '/.feed.tsv') or ''):match('^#([^\n]*)')
      local url, title = (first or ''):match('^(.-)\t(.*)$')
      local s = { folder = f, title = title or n:sub(1, -2), url = url, here = 0 }
      for _, x in ipairs(bento.dir(f) or {}) do local e = x:match('%.(%w+)$') if e and PLAYABLE[e:lower()] then s.here = s.here + 1 end end
      shows[#shows + 1] = s
      if url then by_url[url] = s end
    end
  end
  for _, u in ipairs(feed_urls()) do
    local slug = u:gsub('[?#].*', ''):match('([^/]+)/*$') or u   -- .../rss/ShowName?auth=...
    for _, s in ipairs(shows) do   -- a folder of that name already: the feed's
      if not s.url and not by_url[u] and compact(s.folder:match('[^/]+$')) == compact(slug) then s.url, by_url[u] = u, s end
    end
    if not by_url[u] then
      by_url[u] = { url = u, title = (slug:match('%.') and u:match('//([^/?]+)') or slug) .. '  (not fetched yet)' }
      shows[#shows + 1] = by_url[u]
    end
  end
  table.sort(shows, function(a, b) return natural(a.title) < natural(b.title) end)
end

-- Which episode is this file? Local audio is named by whatever saved it: "0007 - Ep 7 The Quarry (2016).mp3" has to
-- find "Ep 7: The Quarry". The name, less a leading number, flattened, is the title, or starts with it.
local function matcher(eps)   -- -> function(file name) -> the episode, or nil
  local exact, key = {}, {}   -- false: two episodes share it, so it's no evidence
  for _, e in ipairs(eps) do
    local c = compact(e.title)
    exact[c] = exact[c] == nil and e or false
    if #c >= 6 then local k = c:sub(1, 20) key[k] = key[k] == nil and e or false end
  end
  return function(n)
    local c = compact((n:gsub('%.%w+$', ''):gsub('^%d+%s*%-%s*', '')))
    if exact[c] ~= nil then return exact[c] or nil end
    for k = math.min(20, #c), 6, -1 do   -- the longest title the name starts with (a key is a title's first 20)
      local e = key[c:sub(1, k)]
      if e ~= nil then
        local t = e and compact(e.title) or ''
        -- "Episode 12" is not "Episode 1": a title ending in a digit can't be followed by another
        if e and c:sub(1, #t) == t and not (t:match('%d$') and c:sub(#t + 1, #t + 1):match('%d')) then return e end
        return nil
      end
    end
  end
end

local function audio_in(folder)
  local files = {}
  for _, n in ipairs(bento.dir(folder) or {}) do
    local e = n:match('%.(%w+)$')
    if e and PLAYABLE[e:lower()] then files[#files + 1] = n end
  end
  return files
end

local function fetch(s)   -- the feed, into the show's folder (made now, or an old folder that holds its episodes)
  w:status('fetching ' .. s.title .. '...')
  local xml, err = bento.get(s.url)
  if not xml then w:status(s.title .. ': ' .. tostring(err)) return false end
  w:status('reading ' .. s.title .. '...')
  local title, items = parse(xml)
  xml = nil
  if #items == 0 then w:status(s.title .. ': no episodes in it (is it a podcast feed?)') return false end
  if not s.folder then   -- a folder of no feed's with the feed's title, or whose audio is mostly its episodes
    local find, best = matcher(items), 0
    for _, n in ipairs(bento.dir(ROOT) or {}) do
      local f = ROOT .. '/' .. n:sub(1, -2)
      if n:sub(-1) == '/' and n:sub(1, 1) ~= '.' and not read(f .. '/.feed.tsv') then
        if compact(n) == compact(title) then s.folder, best = f, math.huge end
        local files, hits = audio_in(f), 0
        for _, x in ipairs(files) do if find(x) then hits = hits + 1 end end
        if hits > best and hits * 2 >= #files then s.folder, best = f, hits end
      end
    end
    s.folder = s.folder or ROOT .. '/' .. (filename(title) ~= '' and filename(title) or 'show')
    if not bento.isdir(s.folder) then bento.mkdir(s.folder) end
  end
  local o = io.open(s.folder .. '/.feed.tsv', 'w')
  if not o then w:status("can't write " .. s.folder) return false end
  o:write('#', s.url, '\t', title, '\n')
  for _, e in ipairs(items) do
    o:write(e.date, '\t', e.len, '\t', e.ext, '\t', e.bytes, '\t', e.url, '\t', (e.title:gsub('\t', ' ')), '\n')
  end
  o:close()
  s.title = title
  w:status(('%s: %d episodes'):format(title, #items))
  return true
end

-- ---- a show's episodes: the feed's, then any audio in the folder that isn't one of them
local function episodes(s)
  local eps = {}
  local tsv = read(s.folder .. '/.feed.tsv') or ''
  for l in tsv:gmatch('[^\n]+') do
    local d, len, ext, bytes, url, title = l:match('^([^\t#]*)\t(%d*)\t(%w*)\t(%d*)\t([^\t]*)\t(.*)$')
    if d then
      local e = { date = d, len = tonumber(len) or 0, ext = ext, bytes = tonumber(bytes) or 0, url = url, title = title }
      e.file = s.folder .. '/' .. filename(d .. ' ' .. title) .. '.' .. ext
      eps[#eps + 1] = e
    end
  end
  local here, find, loose = {}, matcher(eps), {}
  for _, e in ipairs(eps) do here[e.file:match('[^/]+$')] = e end
  for _, n in ipairs(audio_in(s.folder)) do
    local e = here[n]
    if not e then
      e = find(n)
      if e and e.local_file then e = nil end   -- one file an episode
      if e then e.file, e.local_file = s.folder .. '/' .. n, true end
    end
    if e then e.here = true
    else loose[#loose + 1] = { title = n:gsub('%.%w+$', ''), file = s.folder .. '/' .. n, here = true, date = '', len = 0, bytes = 0 } end
  end
  table.sort(loose, function(a, b) return natural(a.title) > natural(b.title) end)
  for _, e in ipairs(loose) do eps[#eps + 1] = e end
  return eps
end

-- ---- the screen
local view, show, eps = 'library', nil, {}
local rows = {}   -- what each line says now, to change only what changed
local arm_delete  -- the file d was pressed on once

local function downloads()
  local by = {}
  for _, d in ipairs(bento.downloads()) do by[d.path] = d end
  return by
end

local function ep_row(e, dl, now)
  local p = places[e.file]
  local mark
  if now.path == e.file and (now.state == 'playing' or now.state == 'paused' or now.state == 'loading') then mark = now.state == 'paused' and ' || ' or '  > '
  elseif dl and dl.state == 'getting' then mark = dl.size > 0 and ('%3d%%'):format(dl.got * 100 // dl.size) or ' ...'
  elseif dl and dl.state == 'waiting' then mark = 'wait'
  elseif dl and dl.state == 'failed' and not e.here then mark = ' ! '
  elseif e.here then mark = '  * '
  else mark = '    ' end
  local color = (p and p.played) and 'dim' or nil
  if now.path == e.file and now.state ~= 'stopped' then color = 'sel' end
  return mark .. ' ' .. (e.date ~= '' and e.date .. '  ' or '') .. e.title, color
end

local function about(e, dl)   -- the status line for the picked episode
  if not e then return '' end
  local p = places[e.file]
  local bits = {}
  if e.len > 0 then bits[#bits + 1] = clock(e.len) end
  if p and p.played then bits[#bits + 1] = 'played'
  elseif p and p.pos > 0 then bits[#bits + 1] = 'at ' .. clock(p.pos) end
  if dl and dl.state == 'getting' then bits[#bits + 1] = ('getting %.1f of %s MB'):format(dl.got / 2^20, dl.size > 0 and ('%.1f'):format(dl.size / 2^20) or '?')
  elseif dl and dl.state == 'failed' and not e.here then bits[#bits + 1] = 'failed: ' .. (dl.err or '?') .. ' (A tries again)'
  elseif e.here then bits[#bits + 1] = 'A plays'
  elseif not PLAYABLE[e.ext] then bits[#bits + 1] = e.ext .. ': not MP3 or Ogg, so this player can\'t'
  else bits[#bits + 1] = ('A downloads it (%d MB)'):format(e.bytes >> 20) end
  return table.concat(bits, '  ')
end

local function paint(all)   -- the lines that changed (all: start again)
  local now, dl = M.status(), downloads()
  if all then w:clear() rows = {} end
  if view == 'library' then
    for i, s in ipairs(shows) do
      local here, getting = s.here or 0, 0
      if s.folder then
        for p, d in pairs(dl) do if (d.state == 'getting' or d.state == 'waiting') and p:sub(1, #s.folder + 1) == s.folder .. '/' then getting = getting + 1 end end
      end
      local t = s.title .. (here > 0 and ('  (%d here)'):format(here) or '') .. (getting > 0 and ('  %d coming'):format(getting) or '')
      if rows[i] ~= t then if all then w:add(t, s.url and 'link' or nil) else w:set(i, t, s.url and 'link' or nil) end rows[i] = t end
    end
    if #shows == 0 then w:add('No shows. Put feed URLs in ' .. FEEDS .. ', or press a.', 'dim') end
    if all then w:select(#shows > 0 and 1 or 0) end
    w:status('A opens   u fetches every feed   a adds a feed')
  else
    for i, e in ipairs(eps) do
      local d = dl[e.file]
      if d and d.state == 'done' then e.here = true end
      local t, c = ep_row(e, d, now)
      local key = t .. (c or '')
      if rows[i] ~= key then if all then w:add(t, c) else w:set(i, t, c) end rows[i] = key end
    end
    if #eps == 0 then w:add('No episodes. u fetches the feed.', 'dim') end
    local e = eps[w:select()]
    w:status(arm_delete and arm_delete == (e and e.file) and 'd again deletes it' or about(e, e and dl[e.file]))
  end
end

local function open_library(pick)
  view, show = 'library', nil
  w:title('Deadzone - ' .. ROOT)
  scan()
  paint(true)
  for i, s in ipairs(shows) do if s == pick or (pick and s.folder == pick.folder and s.url == pick.url) then w:select(i) end end
end

local function open_show(s)
  if not s.folder and not fetch(s) then return end
  view, show = 'show', s
  w:title(s.title)
  eps = episodes(s)
  paint(true)
  if #eps > 0 then w:select(1) end
  paint()
end

-- ---- playing: from where you were; the place is kept as it plays, and an episode heard to the end is played
local last   -- { path, pos, len } of ours, while it plays
local function track()
  local now = M.status()
  if now.path and now.path:sub(1, #ROOT + 1) == ROOT .. '/' and (now.state == 'playing' or now.state == 'paused') then
    local p = place(now.path)
    if math.abs(p.pos - now.pos) >= 5 then p.pos = now.pos dirty = true end
    last = { path = now.path, pos = now.pos, len = now.len }
  elseif last and now.state == 'stopped' then
    if last.len > 0 and last.pos >= last.len - 30 then local p = place(last.path) p.pos, p.played = 0, true dirty = true end
    last = nil
    save_places()
  end
end

local function play(e)
  local now = M.status()
  if now.path == e.file and (now.state == 'playing' or now.state == 'paused') then M.pause() return end
  local p = places[e.file]
  local from = p and not p.played and p.pos > 5 and p.pos - 3 or 0   -- a few seconds back, to pick up the thread
  local ok, err = M.play({ e.file }, 1, math.floor(from))
  if not ok then w:status(err) end
  if p and p.played then p.played = false dirty = true end
end

-- ---- start
scan()
open_library()

local tick = 0
while true do
  local k, why = w:wait(1000)
  if why == 'closed' then break end
  local i = w:select()
  if k ~= 'd' then arm_delete = nil end
  if view == 'library' then
    local s = shows[i]
    if k == 'up' and i > 1 then w:select(i - 1)
    elseif k == 'down' and i < #shows then w:select(i + 1)
    elseif k == 'enter' and s then open_show(s)
    elseif k == 'u' then
      for _, x in ipairs(shows) do if x.url then fetch(x) end end
      open_library(s)
    elseif k == 'a' then
      local u = w:input('feed URL: ')
      if u and u:match('^https?://') then
        local o = io.open(FEEDS, 'a')
        if o then o:write(u, '\n') o:close() end
        scan()
        if by_url[u] then fetch(by_url[u]) end
        open_library(by_url[u])
      end
    elseif k == 'q' then w:close() break end
  else
    local e = eps[i]
    if k == 'up' and i > 1 then w:select(i - 1)
    elseif k == 'down' and i < #eps then w:select(i + 1)
    elseif k == 'enter' and e then
      if e.here then play(e)
      elseif PLAYABLE[e.ext] and e.url then bento.download(e.url, e.file) end
    elseif k == 'd' and e then
      local d = downloads()[e.file]
      if d and (d.state == 'getting' or d.state == 'waiting') then bento.cancel(e.file)
      elseif e.here and arm_delete == e.file then
        if M.status().path == e.file then M.stop() end
        os.remove(e.file)
        e.here, arm_delete = false, nil
        if not e.url then table.remove(eps, i) paint(true) w:select(math.min(i, #eps)) end
      elseif e.here then arm_delete = e.file end
    elseif k == 'x' and e then
      local p = place(e.file)
      p.played, p.pos, dirty = not p.played, 0, true
      save_places()
    elseif k == 'u' and show.url then
      fetch(show)
      eps = episodes(show)
      paint(true)
    elseif k == 'back' then save_places() open_library(show)
    elseif k == 'q' then w:close() break end
  end
  if k == 'left' or k == 'right' then local now = M.status() if now.state ~= 'stopped' then M.seek(now.pos + (k == 'left' and -15 or 30)) end
  elseif k == ' ' then M.pause() end
  track()
  tick = tick + 1
  if tick % 10 == 0 then save_places() end
  paint()
end
save_places()
