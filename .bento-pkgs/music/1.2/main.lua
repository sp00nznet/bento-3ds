-- music: plays MP3 and Ogg Vorbis. The music goes on after this window closes; the status bar shows the song and
-- the button at the taskbar's right end pauses it.
--   music [folder | file | list.m3u | url]      (default: sdmc:/music, else the shell's folder)
-- Up/Down pick, A plays from there on (A on the song that is playing pauses it), B goes up a folder,
-- Left/Right previous/next song. Keys: space pauses, [ and ] jump 10 s back and on, - and + volume, s stops, q closes.
-- The bottom screen's MUSIC panel (it comes up when a song starts) has the bar to seek with, the buttons and volume.
-- An .m3u lists songs one a line (paths or http:// / nfs:// URLs, relative to the list), for songs on the share.
local M = bento.music
local w = bento.window('Music', 300, 180)
local AUDIO = { mp3 = true, ogg = true }
local function is_audio(p) local e = p:match('%.(%w+)$') return e and AUDIO[e:lower()] end
local function name(p) return ((p:match('([^/]+)$') or p):gsub('%.%w+$', '')) end
local function clock(s) s = math.floor(s or 0) return ('%d:%02d'):format(s // 60, s % 60) end

local items, songs = {}, {}   -- items[line] = { dir = path } or { song = i }; songs = this view's audio files
local folder                  -- the folder shown (nil for a playlist)

local function fill(pick)
  w:clear()
  if #items == 0 then w:add('No songs here (MP3 or Ogg).', 'dim') end
  local sel = 1
  for i, it in ipairs(items) do
    w:add(it.dir and it.dir:match('([^/]+/)$') or '  ' .. name(songs[it.song]), it.dir and 'link' or nil)
    if (it.dir or songs[it.song]) == pick then sel = i end
  end
  w:select(#items > 0 and sel or 0)
end

local function show(d, pick)
  if d:sub(-1) ~= '/' then d = d .. '/' end
  local list, err = bento.dir(d)
  if not list then w:status(err) return end
  table.sort(list, function(a, b)
    local da, db = a:sub(-1) == '/', b:sub(-1) == '/'
    if da ~= db then return da end
    return a:lower() < b:lower()
  end)
  folder, items, songs = d, {}, {}
  for _, n in ipairs(list) do
    if n:sub(-1) == '/' then items[#items + 1] = { dir = d .. n }
    elseif is_audio(n) then songs[#songs + 1] = d .. n items[#items + 1] = { song = #songs } end
  end
  w:title('Music - ' .. d)
  fill(pick)
end

local function playlist(p)   -- an .m3u: here or on the share
  local text
  if p:match('://') then text = bento.get(p)
  else local f = io.open(p) if f then text = f:read('a') f:close() end end
  if not text then w:status("can't read " .. p) return end
  local base = p:match('^(.*/)') or ''
  folder, items, songs = nil, {}, {}
  for l in text:gmatch('[^\r\n]+') do
    if not l:match('^%s*#') and l:match('%S') then
      if not l:match('://') and not l:match('^%a+:/') then l = base .. l end
      songs[#songs + 1] = l
      items[#items + 1] = { song = #songs }
    end
  end
  w:title('Music - ' .. name(p))
  fill()
end

local function play(i)
  local ok, err = M.play(songs, i)
  if not ok then w:status(err) end
end

-- what to show first: the argument, else the folder of the song already playing, else sdmc:/music
local a, now = arg[1], M.status()
if a and not a:match('://') then a = bento.abs(a) end
if a and a:lower():match('%.m3u$') then playlist(a)
elseif a and a:match('://') then songs, items = { a }, { { song = 1 } } fill() if not APP.restored then play(1) end
elseif a and is_audio(a) then show(a:match('^(.*/)'), a) if items[w:select()] and not APP.restored then play(items[w:select()].song) end
elseif a then show(a)
elseif now.path and not now.path:match('://') then show(now.path:match('^(.*/)'), now.path)
else show(bento.isdir('sdmc:/music') and 'sdmc:/music' or bento.cwd()) end

local marked, last_status
local function refresh()
  local s = M.status()
  local mark   -- the line of the song that's on, if this view has it
  for i, it in ipairs(items) do if it.song and songs[it.song] == s.path then mark = i end end
  if marked and marked ~= mark and items[marked] then w:set(marked, '  ' .. name(songs[items[marked].song])) end
  if mark and s.state ~= 'stopped' then w:set(mark, (s.state == 'paused' and '||' or '> ') .. name(s.path), 'sel') end
  marked = mark
  local st
  if s.state == 'stopped' then st = s.err and ('error: ' .. s.err) or 'A plays   B up   Left/Right prev/next   - + volume'
  elseif s.state == 'loading' then st = 'loading ' .. name(s.path or '') .. '...'
  else st = ('%s %s  %s / %s  (%d of %d)'):format(s.state == 'paused' and '||' or '>', name(s.path), clock(s.pos), clock(s.len), s.index, s.count) end
  if st ~= last_status then w:status(st) last_status = st end
end

while true do
  local k, why = w:wait(500)
  if why == 'closed' then break end
  local i = w:select()
  local it = items[i]
  if k == 'up' and i > 1 then w:select(i - 1)
  elseif k == 'down' and i < #items then w:select(i + 1)
  elseif k == 'enter' and it and it.dir then show(it.dir)
  elseif k == 'enter' and it then
    local s = M.status()
    if s.path == songs[it.song] and (s.state == 'playing' or s.state == 'paused') then M.pause() else play(it.song) end
  elseif k == 'back' and folder and folder:match('^(.*/)[^/]+/$') then show(folder:match('^(.*/)[^/]+/$'), folder)
  elseif k == 'left' then M.skip(-1)
  elseif k == 'right' then M.skip(1)
  elseif k == ' ' then M.pause()
  elseif k == '[' or k == ']' then local s = M.status() M.seek(s.pos + (k == '[' and -10 or 10))
  elseif k == '-' or k == '+' or k == '=' then M.volume(M.volume() + (k == '-' and -25 or 25))   -- the MUSIC panel shows it
  elseif k == 's' then M.stop()
  elseif k == 'q' then w:close() break end
  refresh()
end
