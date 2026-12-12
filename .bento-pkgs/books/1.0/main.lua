-- books: reads EPUB and plain-text books, a page at a time.
--   books [book.epub | book.txt | folder]      (default: sdmc:/books, else the shell's folder)
-- In the list: Up/Down pick, A opens, B goes up a folder.
-- Reading: Right/Down/A next page, Left/Up previous page, B back to the list.
-- Keys: r turns the page for holding the console like a book (top screen on the left, then the right, then back),
--       f switches between the big and the small font, c goes to a chapter.
-- Your place in each book is kept in APP.data/places (as chapter and paragraph, so it survives a new font or turn).
local w = bento.window('Books', 400, 228)
local BOOK = { epub = true, txt = true }
local function ext(p) return (p:match('%.(%w+)$') or ''):lower() end
local function natural(s) return s:lower():gsub('%d+', function(d) return ('%012d'):format(tonumber(d)) end) end
local function ulen(s) return utf8.len(s) or #s end   -- not UTF-8 (an old .txt): count bytes

-- ---- what's kept: the place in each book ("chapter paragraph"), and how pages are shown
local PLACES = APP.data .. '/places'
local places, prefs = {}, { turn = 'off', font = 'big' }
do
  local f = io.open(PLACES)
  if f then
    for l in f:lines() do
      local k, v = l:match('^(.-)\t(.-)%s*$')
      if k and k:sub(1, 1) == '*' then prefs[k:sub(2)] = v elseif k then places[k] = v end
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

-- ---- turning a book into chapters of paragraphs ({ text, heading = bool })
local ENT = { amp = '&', lt = '<', gt = '>', quot = '"', apos = "'", nbsp = ' ', mdash = '—', ndash = '–',
  hellip = '…', lsquo = '‘', rsquo = '’', ldquo = '“', rdquo = '”', copy = '©', shy = '' }
local BLOCK = { p = 1, div = 1, br = 1, li = 1, blockquote = 1, tr = 1, section = 1, hr = 1, dt = 1, dd = 1,
  pre = 1, table = 1, ul = 1, ol = 1, title = 1, figcaption = 1 }

local function paragraphs(html)   -- XHTML to paragraphs: blocks break, other tags go, entities are decoded
  html = html:gsub('<!%-%-.-%-%->', ''):gsub('<[!?][^>]*>', ''):gsub('<head.-</head>', ''):gsub('<style.-</style>', ''):gsub('<script.-</script>', '')
  html = html:gsub('<(/?)([%w:]+)[^>]*>', function(close, name)
    name = name:lower()
    if name:match('^h%d$') then return close == '' and '\1\2' or '\1' end   -- \2 marks a heading
    return BLOCK[name] and '\1' or ''
  end)
  html = html:gsub('&(#?)(%w+);', function(hash, v)
    if hash == '#' then
      local n = v:match('^[xX]') and tonumber(v:sub(2), 16) or tonumber(v)
      return n and n < 0x110000 and utf8.char(n) or ''
    end
    return ENT[v] or ''
  end)
  local out = {}
  for chunk in (html .. '\1'):gmatch('([^\1]*)\1') do
    local heading = chunk:find('\2', 1, true) ~= nil
    local t = chunk:gsub('\2', ''):gsub('%s+', ' '):gsub('^ ', ''):gsub(' $', '')
    if t ~= '' then out[#out + 1] = { text = t, heading = heading } end
  end
  return out
end

local function urldecode(s) return (s:gsub('%%(%x%x)', function(h) return string.char(tonumber(h, 16)) end)) end
local function fold(p)   -- a/b/../c -> a/c
  local out = {}
  for seg in p:gmatch('[^/]+') do if seg == '..' then out[#out] = nil elseif seg ~= '.' then out[#out + 1] = seg end end
  return table.concat(out, '/')
end

local function open_epub(path)   -- returns title, { names of chapter files in reading order }, load(i)
  local c, err = bento.unpack(path, 'META-INF/container.xml')
  if not c then return nil, err end
  local opf = c:match('full%-path%s*=%s*["\']([^"\']+)["\']')
  if not opf then return nil, 'no package file in container.xml' end
  local o, oerr = bento.unpack(path, opf)
  if not o then return nil, oerr end
  local base = opf:match('^(.*/)') or ''
  local man = {}
  for item in o:gmatch('<[%w:]*item%s[^>]*>') do
    local id, href = item:match('%sid%s*=%s*["\']([^"\']*)'), item:match('href%s*=%s*["\']([^"\']*)')
    if id and href then man[id] = fold(base .. urldecode(href:gsub('#.*$', ''))) end
  end
  local chapters = {}
  for ref in o:gmatch('<[%w:]*itemref%s[^>]*>') do
    local id = ref:match('idref%s*=%s*["\']([^"\']*)')
    if man[id] then chapters[#chapters + 1] = man[id] end
  end
  if #chapters == 0 then return nil, 'no chapters in the spine' end
  local title = o:match('<dc:title[^>]*>(.-)</dc:title>')
  return title, chapters, function(i)
    local x, e = bento.unpack(path, chapters[i])
    if not x then return { { text = '(' .. tostring(e) .. ')' } } end
    return paragraphs(x)
  end
end

local function open_txt(path)   -- paragraphs split at blank lines, in chapters of 300 (so a big file wraps quickly)
  local f, err = io.open(path, 'rb')
  if not f then return nil, err end
  local text = f:read('a'):gsub('\r', '')
  f:close()
  local paras = {}
  for p in (text .. '\n\n'):gmatch('(.-)\n%s*\n') do
    p = p:gsub('%s+', ' '):gsub('^ ', ''):gsub(' $', '')
    if p ~= '' then paras[#paras + 1] = { text = p } end
  end
  local chapters = {}
  for i = 1, math.max(1, math.ceil(#paras / 300)) do chapters[i] = i end
  return path:match('([^/]+)%.%w+$'), chapters, function(i) return table.move(paras, (i - 1) * 300 + 1, i * 300, 1, {}) end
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
    return natural(a) < natural(b)
  end)
  folder, items = d, {}
  w:font('small')
  w:clear()
  w:title('Books - ' .. d)
  local sel = 1
  for _, n in ipairs(names) do
    local dir = n:sub(-1) == '/'
    if dir or BOOK[ext(n)] then
      items[#items + 1] = { path = d .. n, dir = dir }
      local at = places[d .. n]
      w:add((dir and n or '  ' .. n) .. (at and '  (started)' or ''), dir and 'link' or nil)
      if d .. n == pick then sel = #items end
    end
  end
  if #items == 0 then w:add('No books here (EPUB or .txt).', 'dim') w:select(0) else w:select(sel) end
  w:status('A opens   B up a folder')
end

-- ---- reading: the chapter is wrapped into lines ({ text, para, heading }); a page is a window's worth of them
local book   -- { path, title, chapters, load, ch, lines, top }

local function layout()
  w:book(prefs.turn ~= 'off' and prefs.turn or false)
  w:font(prefs.font)
end

local function wrap(paras, cols)
  local lines = {}
  for pi, p in ipairs(paras) do
    local line = ''
    local function out(s) lines[#lines + 1] = { text = s, para = pi, heading = p.heading } end
    for word in p.text:gmatch('%S+') do
      if line == '' then line = word
      elseif ulen(line) + 1 + ulen(word) <= cols then line = line .. ' ' .. word
      else out(line) line = word end
      while ulen(line) > cols do   -- a word longer than the line
        local cut = utf8.len(line) and utf8.offset(line, cols + 1) or cols + 1
        out(line:sub(1, cut - 1))
        line = line:sub(cut)
      end
    end
    if line ~= '' then out(line) end
    if pi < #paras then lines[#lines + 1] = { text = '', para = pi } end   -- a blank line between paragraphs
  end
  return lines
end

local function rows() return w:rows() - 1 end   -- the last row is the status line

local function show()
  w:clear()
  local n = rows()
  for i = book.top, math.min(#book.lines, book.top + n - 1) do
    local l = book.lines[i]
    w:add(l.text, l.heading and 'title' or nil)
  end
  local pages = math.max(1, math.ceil(#book.lines / n))
  local page = math.min(pages, (book.top - 1) // n + 1)
  local pct = math.floor(((book.ch - 1) + page / pages) / #book.chapters * 100)
  w:status(('ch %d/%d  p %d/%d  %d%%'):format(book.ch, #book.chapters, page, pages, pct))
  local para = book.lines[book.top] and book.lines[book.top].para or 1
  places[book.path] = book.ch .. ' ' .. para
  save()
end

local function chapter(i, at)   -- at: a paragraph to start on, or 'end'
  book.ch = math.max(1, math.min(#book.chapters, i))
  w:status(('ch %d/%d  loading...'):format(book.ch, #book.chapters))
  book.paras = book.load(book.ch)
  book.lines = wrap(book.paras, w:cols())
  if #book.lines == 0 then book.lines = { { text = '', para = 1 } } end
  local n = rows()
  book.top = 1
  if at == 'end' then book.top = math.max(1, (#book.lines - 1) // n * n + 1)
  elseif at then
    for li, l in ipairs(book.lines) do if l.para >= at then book.top = li break end end
    book.top = (book.top - 1) // n * n + 1   -- on a page boundary
  end
  show()
end

local function rewrap()   -- a new font or turn: wrap again and keep the paragraph at the top
  local para = book.lines[book.top] and book.lines[book.top].para or 1
  layout()
  book.lines = wrap(book.paras, w:cols())
  book.top = 1
  for li, l in ipairs(book.lines) do if l.para >= para then book.top = li break end end
  book.top = (book.top - 1) // rows() * rows() + 1
  show()
end

local function open(path)
  w:status('opening ' .. path:match('[^/]+$') .. '...')
  local title, chapters, load
  if ext(path) == 'epub' then title, chapters, load = open_epub(path) else title, chapters, load = open_txt(path) end
  if not title and type(chapters) ~= 'table' then w:status(tostring(chapters)) return end
  book = { path = path, title = title or path:match('[^/]+$'), chapters = chapters, load = load }
  w:title(book.title)
  layout()
  local ch, para = (places[path] or ''):match('^(%d+) (%d+)$')
  chapter(tonumber(ch) or 1, tonumber(para))
end

local function next_page()
  if book.top + rows() <= #book.lines then book.top = book.top + rows() show()
  elseif book.ch < #book.chapters then chapter(book.ch + 1) end
end

local function prev_page()
  if book.top > 1 then book.top = math.max(1, book.top - rows()) show()
  elseif book.ch > 1 then chapter(book.ch - 1, 'end') end
end

-- ---- start
local a = arg[1] and bento.abs(arg[1])
if a and BOOK[ext(a)] then list(a:match('^(.*/)'), a) open(a)
else list(a or (bento.isdir('sdmc:/books') and 'sdmc:/books' or bento.cwd())) end

while true do
  local k = w:wait()
  if k == nil then break end
  if not book then
    local i = w:select()
    local it = items[i]
    if k == 'up' and i > 1 then w:select(i - 1)
    elseif k == 'down' and i < #items then w:select(i + 1)
    elseif k == 'enter' and it and it.dir then list(it.path)
    elseif k == 'enter' and it then open(it.path)
    elseif k == 'back' and folder:match('^(.*/)[^/]+/$') then list(folder:match('^(.*/)[^/]+/$'), folder)
    elseif k == 'q' then w:close() break end
  else
    if k == 'right' or k == 'down' or k == 'enter' or k == ' ' then next_page()
    elseif k == 'left' or k == 'up' then prev_page()
    elseif k == 'back' then
      local p = book.path
      book = nil
      w:book(false)
      list(folder, p)
    elseif k == 'r' then
      prefs.turn = ({ off = 'left', left = 'right', right = 'off' })[prefs.turn] or 'off'
      save() rewrap()
    elseif k == 'f' then
      prefs.font = prefs.font == 'big' and 'small' or 'big'
      save() rewrap()
    elseif k == 'c' then
      local s = w:input(('chapter (1-%d): '):format(#book.chapters))
      if s and tonumber(s) then chapter(tonumber(s)) else show() end
    elseif k == 'q' then w:close() break end
  end
end
