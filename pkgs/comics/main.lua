-- comics: reads comics (.cbz .cbr, or any zip/rar/7z of pictures), folders of pictures, and single pictures (JPEG, PNG).
--   comics [comic | folder | picture]      (default: sdmc:/comics, else the shell's folder)
-- In the list: Up/Down pick, A opens, B goes up a folder.
-- Reading: Left/Right (or A) turn the page, Up/Down scroll it (and turn at the ends), B back to the list.
-- Keys: r turns the page for holding the console like a book (top screen on the left, then the right, then back),
--       z switches between fitting the width and the whole page, g goes to a page number.
-- Your page in each comic is kept in APP.data/places, so a comic opens where you left it.
local w = bento.window('Comics', 400, 228)
local ARCHIVE = { cbz = true, cbr = true, cb7 = true, zip = true, rar = true, ['7z'] = true }
local PICTURE = { jpg = true, jpeg = true, png = true }
local function ext(p) return (p:match('%.(%w+)$') or ''):lower() end
local function natural(s) return s:lower():gsub('%d+', function(d) return ('%012d'):format(tonumber(d)) end) end
local function by_name(a, b) return natural(a) < natural(b) end

-- ---- what's kept: the page in each comic, and how pages are shown
local PLACES = APP.data .. '/places'
local places, prefs = {}, { turn = 'off', fit = 'width' }
do
  local f = io.open(PLACES)
  if f then
    for l in f:lines() do
      local k, v = l:match('^(.-)\t(.-)%s*$')
      if k and k:sub(1, 1) == '*' then prefs[k:sub(2)] = v elseif k then places[k] = tonumber(v) end
    end
    f:close()
  end
end
local function save()
  local o = io.open(PLACES .. '.tmp', 'w')
  if not o then return end
  for k, v in pairs(prefs) do o:write('*', k, '\t', v, '\n') end
  for k, v in pairs(places) do o:write(k, '\t', v, '\n') end
  o:close()
  os.remove(PLACES)
  os.rename(PLACES .. '.tmp', PLACES)
end

-- ---- the list
local items, folder = {}, nil
local function list(d, pick)
  if d:sub(-1) ~= '/' then d = d .. '/' end
  local names, err = bento.dir(d)
  if not names then w:status(err) return end
  table.sort(names, function(a, b)
    local da, db = a:sub(-1) == '/', b:sub(-1) == '/'
    if da ~= db then return da end
    return by_name(a, b)
  end)
  folder, items = d, {}
  w:canvas(false)
  w:clear()
  w:title('Comics - ' .. d)
  local sel = 1
  for _, n in ipairs(names) do
    local kind = n:sub(-1) == '/' and 'dir' or ARCHIVE[ext(n)] and 'comic' or PICTURE[ext(n)] and 'picture'
    if kind then
      items[#items + 1] = { path = d .. n, kind = kind }
      local page = places[d .. n]
      w:add((kind == 'dir' and n or '  ' .. n) .. (page and ('  (page %d)'):format(page) or ''), kind == 'dir' and 'link' or nil)
      if d .. n == pick then sel = #items end
    end
  end
  if #items == 0 then w:add('No comics or pictures here.', 'dim') w:select(0)
  else w:select(sel) end
  w:status('A opens   B up a folder')
end

-- ---- reading
local book   -- { path, pages = {names}, load = function(i) -> data, i, at = scroll }
local VW, VH, img

local function layout()   -- the window or the page, and a canvas to fill it
  if prefs.turn ~= 'off' then w:book(prefs.turn) VW, VH = w:canvas(240, 390)
  else w:book(false) VW, VH = w:canvas(398, 200) end
end

local function show()
  w:fill(0, 0, VW, VH, 0x2104)
  if not img then return end
  local x = (VW - img.w) // 2
  local y = img.h <= VH and (VH - img.h) // 2 or -book.at
  w:blit(x, y, img.w, img.h, img.px)
  local where = img.h > VH and ('  %d%%'):format(book.at * 100 // (img.h - VH)) or ''
  w:status(('%d/%d%s  %s'):format(book.i, #book.pages, where, prefs.fit == 'width' and 'fit width' or 'whole page'))
end

local function turn_to(i, from_end)
  i = math.max(1, math.min(#book.pages, i))
  w:status(('%d/%d  loading...'):format(i, #book.pages))
  local data, err = book.load(i)
  local pw, ph, px
  if data then pw, ph, px = bento.image(data, VW, prefs.fit == 'width' and 4096 or VH) end
  if not pw then
    img = nil
    book.i = i
    w:fill(0, 0, VW, VH, 0x2104)
    w:status(('%d/%d  %s: %s'):format(i, #book.pages, book.pages[i], tostring(px or err)))
    return
  end
  img = { w = pw, h = ph, px = px }
  book.i, book.at = i, from_end and math.max(0, ph - VH) or 0
  places[book.path] = i
  save()
  show()
end

local function open(it)
  local pages, load = {}, nil
  if it.kind == 'comic' then
    w:status('opening ' .. it.path:match('[^/]+$') .. '...')
    local names, err = bento.archive(it.path)
    if not names then w:status(err) return end
    for _, n in ipairs(names) do if PICTURE[ext(n)] and not n:match('__MACOSX') then pages[#pages + 1] = n end end
    load = function(i) return bento.unpack(it.path, pages[i]) end
  else   -- a picture: every picture in its folder, from this one
    for _, x in ipairs(items) do if x.kind == 'picture' then pages[#pages + 1] = x.path end end
    load = function(i)
      local f, err = io.open(pages[i], 'rb')
      if not f then return nil, err end
      local d = f:read('a')
      f:close()
      return d
    end
  end
  table.sort(pages, by_name)
  if #pages == 0 then w:status('no pictures in it') return end
  local first = places[it.path] or 1
  if it.kind == 'picture' then for i, p in ipairs(pages) do if p == it.path then first = i end end end
  book = { path = it.kind == 'picture' and folder or it.path, pages = pages, load = load, i = first, at = 0 }
  w:title(it.path:match('[^/]+$'))
  layout()
  turn_to(first)
end

local function close_book()
  w:book(false)
  local p = book.path
  book, img = nil, nil
  list(folder, p)
end

-- ---- start
local a = arg[1] and bento.abs(arg[1])
if a and (ARCHIVE[ext(a)] or PICTURE[ext(a)]) then
  list(a:match('^(.*/)'), a)
  open({ path = a, kind = ARCHIVE[ext(a)] and 'comic' or 'picture' })
else list(a or (bento.isdir('sdmc:/comics') and 'sdmc:/comics' or bento.cwd())) end

while true do
  local k = w:wait()
  if k == nil then break end
  if not book then
    local i = w:select()
    local it = items[i]
    if k == 'up' and i > 1 then w:select(i - 1)
    elseif k == 'down' and i < #items then w:select(i + 1)
    elseif k == 'enter' and it and it.kind == 'dir' then list(it.path)
    elseif k == 'enter' and it then open(it)
    elseif k == 'back' and folder:match('^(.*/)[^/]+/$') then list(folder:match('^(.*/)[^/]+/$'), folder)
    elseif k == 'q' then w:close() break end
  else
    local step = VH * 3 // 4
    if k == 'right' or k == 'enter' then if book.i < #book.pages then turn_to(book.i + 1) end
    elseif k == 'left' then if book.i > 1 then turn_to(book.i - 1, false) end
    elseif k == 'down' then
      if img and book.at < img.h - VH then book.at = math.min(img.h - VH, book.at + step) show()
      elseif book.i < #book.pages then turn_to(book.i + 1) end
    elseif k == 'up' then
      if img and book.at > 0 then book.at = math.max(0, book.at - step) show()
      elseif book.i > 1 then turn_to(book.i - 1, true) end
    elseif k == 'back' then close_book()
    elseif k == 'r' then
      prefs.turn = ({ off = 'left', left = 'right', right = 'off' })[prefs.turn] or 'off'
      save() layout() turn_to(book.i)
    elseif k == 'z' then
      prefs.fit = prefs.fit == 'width' and 'page' or 'width'
      save() turn_to(book.i)
    elseif k == 'g' then
      w:canvas(false)   -- the prompt shows on lines, not on a picture
      local s = w:input('page (1-' .. #book.pages .. '): ')
      layout()
      turn_to(tonumber(s) or book.i)
    elseif k == 'q' then w:close() break end
  end
end
