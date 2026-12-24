-- The shell's built-in commands, loaded into every shell's Lua state (shell.c embeds this file).
-- Words typed at the prompt ("cp a.txt notes/") become calls to these ("cp('a.txt', 'notes/')").
local B = bento
local ROOT = 'sdmc:/3ds/bento'
local APPS, DATA = ROOT .. '/apps', ROOT .. '/data'

local function try(v, e, ...) if not v then error(e, 0) end return v, e, ... end   -- assert, minus the position

function B.abs(p)   -- absolute, with . and .. folded
  p = p or '.'
  if not p:find(':') and p:sub(1, 1) ~= '/' then local c = B.cwd(); p = c .. (c:sub(-1) == '/' and '' or '/') .. p end
  if not p:find(':') then p = 'sdmc:' .. p end   -- a bare /path (the 3DS cwd can come back as just /)
  local dev, rest = p:match('^([^:]+:)(.*)$')
  local t = {}
  for seg in rest:gmatch('[^/]+') do
    if seg == '..' then t[#t] = nil elseif seg ~= '.' then t[#t + 1] = seg end
  end
  return dev .. '/' .. table.concat(t, '/')
end
local abs = B.abs
local function into(a, b) b = abs(b) if B.isdir(b) then return b .. '/' .. a:match('[^/]*$') end return b end

local function mkdirs(p)   -- mkdir -p
  local dev, rest = p:match('^([^:]+:)(.*)$')
  local cur = dev
  for seg in rest:gmatch('[^/]+') do cur = cur .. '/' .. seg if not B.isdir(cur) then try(B.mkdir(cur)) end end
end

local function rmtree(p)   -- rm -r
  if B.isdir(p) then
    for _, e in ipairs(B.dir(p) or {}) do rmtree(p .. '/' .. (e:gsub('/$', ''))) end
    return B.rmdir(p)
  end
  return os.remove(p)
end

-- ---- files
function ls(p)
  local t = try(B.dir(abs(p)))
  table.sort(t, function(a, b)
    local da, db = a:sub(-1) == '/', b:sub(-1) == '/'
    if da ~= db then return da end
    return a:lower() < b:lower()
  end)
  local w = 1
  for _, n in ipairs(t) do w = math.max(w, #n + 2) end
  local per, row = math.max(1, B.cols() // w), {}
  for i, n in ipairs(t) do
    row[#row + 1] = n .. string.rep(' ', w - #n)
    if #row == per or i == #t then print(table.concat(row)) row = {} end
  end
end
function cd(p) try(B.chdir(abs(p or 'sdmc:/'))) end
function pwd() print(B.cwd()) end
function cat(p) local f = try(io.open(abs(p), 'rb')) for l in f:lines() do print(l) end f:close() end
function cp(a, b)
  local i = try(io.open(abs(a), 'rb'))
  local o = try(io.open(into(a, b), 'wb'))
  while true do local s = i:read(65536) if not s then break end try(o:write(s)) end
  i:close() try(o:close())
end
function mv(a, b) try(os.rename(abs(a), into(a, b))) end
function rm(p) try(os.remove(abs(p))) end
function mkdir(p) try(B.mkdir(abs(p))) end
function rmdir(p) try(B.rmdir(abs(p))) end
function edit(p) B.edit(abs(p)) end
function view(p) B.view(abs(p)) end
function files(p) B.files(abs(p)) end
function open(p) B.open(abs(p)) end   -- in the app its kind of file belongs to, as A in Files does
function run(p) return dofile(abs(p)) end
function launch(p, back) B.launch(abs(p), back) end   -- a .3dsx; BENTO closes and it starts (needs Luma3DS); back: BENTO's path as its argv[1]
function clear() B.clear() end
sleep = B.sleep

-- w:input(prompt, [text]): ask for a line in a window; the text, or nil if Esc or the window closes
function B._win.input(w, prompt, text)
  w:prompt(prompt, text)
  while true do
    local ev, t = w:wait()
    if ev == 'line' then w:prompt(nil) return t end
    if ev == 'esc' or ev == nil then w:prompt(nil) return nil end
  end
end

-- ---- packages: <source>/index.txt lists "name<TAB>version<TAB>about"; <source>/<name>/<version>/ holds the files
-- and a MANIFEST of them. Installed copies live in apps/<name>/ (with VERSION); an app's own data goes in
-- data/<name>/, which installs and updates never touch.
function B.source()   -- sdmc:/3ds/bento/pkg.cfg "source=", else PULLDOWN's server + /.bento-pkgs, else GitHub
  for _, f in ipairs({ ROOT .. '/pkg.cfg', 'sdmc:/3ds/pulldown/config.ini' }) do
    local h = io.open(f)
    if h then
      local txt = h:read('a') h:close()
      local src = txt:match('source=([^\r\n]+)')
      if src then return (src:gsub('/+$', '')) end
      local srv = txt:match('server=([^\r\n]+)')
      if srv then return (srv:gsub('/+$', '')) .. '/.bento-pkgs' end
    end
  end
  return 'https://raw.githubusercontent.com/sp00nznet/bento-3ds/master/.bento-pkgs'   -- this repo's packages
end

local function fetch(path)
  local s, e = B.get(B.source() .. '/' .. path)
  if not s then error(path .. ': ' .. e, 0) end
  return s
end

local function index()
  local t = {}
  for line in fetch('index.txt'):gmatch('[^\r\n]+') do
    local n, v, a = line:match('^([%w_%-]+)\t(%S+)\t?(.*)$')
    if n then t[#t + 1] = { name = n, ver = v, about = a } end
  end
  return t
end

local function installed(name)
  local f = io.open(APPS .. '/' .. name .. '/VERSION')
  if not f then return nil end
  local v = f:read('l') f:close()
  return v
end

local function install(e)
  local base = e.name .. '/' .. e.ver .. '/'
  print(e.name .. ' ' .. e.ver .. ':')
  local files = {}
  for l in fetch(base .. 'MANIFEST'):gmatch('[^\r\n]+') do
    -- the share is not trusted to stay inside the package's folder
    if l:find('%.%.') or l:find('^/') or l:find(':') or l:find('\\', 1, true) then error('bad path in package: ' .. l, 0) end
    files[#files + 1] = l
  end
  local tmp, dst = APPS .. '/' .. e.name .. '.new', APPS .. '/' .. e.name
  mkdirs(APPS)
  rmtree(tmp)
  try(B.mkdir(tmp))
  for _, f in ipairs(files) do
    local data = fetch(base .. f)
    local dir = (tmp .. '/' .. f):match('^(.*)/[^/]*$')
    mkdirs(dir)
    local o = try(io.open(tmp .. '/' .. f, 'wb'))
    try(o:write(data)) try(o:close())
    print(('  %-24s %7d bytes'):format(f, #data))
  end
  local v = try(io.open(tmp .. '/VERSION', 'w')) v:write(e.ver, '\n') v:close()
  v = try(io.open(tmp .. '/ABOUT', 'w')) v:write(e.about, '\n') v:close()
  rmtree(dst)   -- the old copy goes only once the new one is complete
  try(os.rename(tmp, dst))
  B.rescan()   -- its tile
  print(e.name .. ' ' .. e.ver .. ' installed. It is under Apps in the menu, or type ' .. e.name .. '.')
end

local function local_apps()
  local t = {}
  for _, n in ipairs(B.dir(APPS) or {}) do
    n = n:gsub('/$', '')
    if not n:find('%.new$') and installed(n) then t[#t + 1] = n end
  end
  table.sort(t)
  return t
end

function pkg(cmd, name)
  cmd = cmd or 'list'
  if cmd == 'list' then
    print('from ' .. B.source())
    local idx = index()
    for _, e in ipairs(idx) do
      local have = installed(e.name)
      local note = not have and '' or have == e.ver and '  [installed]' or '  [update: ' .. have .. ']'
      print(('%-10s %-6s %s%s'):format(e.name, e.ver, e.about, note))
    end
    if #idx == 0 then print('(no packages)') end
    print('pkg install <name>   pkg update   pkg remove <name>   pkg installed')
  elseif cmd == 'install' then
    if not name then error('pkg install <name>', 0) end
    print('getting ' .. name .. ' from ' .. B.source() .. ' ...')
    for _, e in ipairs(index()) do if e.name == name then return install(e) end end
    error('no package called ' .. name, 0)
  elseif cmd == 'update' then
    print('checking ' .. B.source() .. ' ...')
    local n = 0
    for _, e in ipairs(index()) do
      local have = installed(e.name)
      if have and have ~= e.ver then install(e) n = n + 1 end
    end
    print(n == 0 and 'everything is up to date' or n .. ' updated')
  elseif cmd == 'remove' then
    if not name or not installed(name) then error('not installed: ' .. tostring(name), 0) end
    try(rmtree(APPS .. '/' .. name))
    B.rescan()
    print('removed ' .. name .. ' (its data in ' .. DATA .. '/' .. name .. ' stays)')
  elseif cmd == 'installed' then
    for _, n in ipairs(local_apps()) do print(('%-10s %s'):format(n, installed(n))) end
  else
    error('pkg [list|install <name>|update|remove <name>|installed]', 0)
  end
end

function start(...) B.start(table.concat({ ... }, ' ')) end   -- run a line in the background (start irc)

-- ---- boot: BENTO as sdmc:/boot.3dsx, the file Luma3DS's homebrew loader starts when nobody told it which: at
-- power-on (with Luma's "Hbmenu autoboot"), and whenever a program started from BENTO ends. What was there (the
-- Homebrew Launcher) is kept as sdmc:/3ds/hbmenu.3dsx, and `boot off` puts it back.
-- ROOT/boot says it's ours: which file it was copied from, and its size then.
local BOOT, NEW, KEPT, NOTE = 'sdmc:/boot.3dsx', 'sdmc:/boot.3dsx.new', 'sdmc:/3ds/hbmenu.3dsx', ROOT .. '/boot'
local function size(p) local f = io.open(p, 'rb') if not f then return nil end local n = f:seek('end') f:close() return n end
local function boot_note()
  local f = io.open(NOTE)
  if not f then return nil end
  local src, n = f:read('l', 'l') f:close()
  return src and (src:gsub('\r', '')), tonumber(n)
end

local function boot_on(src)
  local from, had = boot_note()
  local n = size(src)
  local f = try(io.open(src, 'rb'))
  local magic = f:read(4) f:close()
  if magic ~= '3DSX' then error(src .. ' is not a .3dsx', 0) end
  cp(src, NEW)
  if size(NEW) ~= n then os.remove(NEW) error('the copy came out wrong (card full?); nothing has changed', 0) end
  local there = size(BOOT)
  if there and not (from and there == had) then   -- not our copy: somebody's launcher, so keep it
    if from then os.remove(KEPT)                  -- a newer one than we kept
    elseif size(KEPT) then os.remove(NEW) error(KEPT .. ' is in the way: move or rename it first', 0) end
    local ok, e = os.rename(BOOT, KEPT)
    if not ok then os.remove(NEW) error("can't move the old " .. BOOT .. ': ' .. e, 0) end
  elseif there then try(os.remove(BOOT)) end
  try(os.rename(NEW, BOOT))
  f = try(io.open(NOTE, 'w')) f:write(src, '\n', n, '\n') try(f:close())
end

function boot(cmd)
  local src, had = boot_note()
  if cmd == 'on' then
    src = src or B.self()
    if src == BOOT then error('BENTO is ' .. BOOT .. ' already', 0) end
    boot_on(src)
    print('BENTO is ' .. BOOT .. ' now. Programs you start from it come back to it.')
    if size(KEPT) then print('The Homebrew Launcher is ' .. KEPT .. ' (under 3DS apps).') end
    print('To power on into it: hold SELECT while turning the console on, set "Hbmenu autoboot" to 3DS, press START.')
  elseif cmd == 'off' then
    if not src then error('BENTO is not set up as ' .. BOOT, 0) end
    if size(BOOT) == had then try(os.remove(BOOT)) end   -- anything else there isn't ours to remove
    if size(KEPT) and not size(BOOT) then try(os.rename(KEPT, BOOT)) end
    os.remove(NOTE)
    print(size(BOOT) and 'The Homebrew Launcher is ' .. BOOT .. ' again.' or 'There is no ' .. BOOT .. ' now.')
    print('Set "Hbmenu autoboot" back to Off in Luma (hold SELECT at power-on) if you turned it on.')
  elseif cmd == 'check' then   -- at each start from boot.3dsx: was the BENTO it came from updated?
    local n = src and size(src)
    if n and n ~= had then boot_on(src) print('BENTO was updated: the new one starts next time.') end
  elseif cmd then error('boot [on|off]', 0)
  else
    print(src and 'on: ' .. BOOT .. ' is BENTO, from ' .. src or 'off: programs end in the Homebrew Launcher')
    print('boot on   boot off')
  end
end

function B.app(name, ...)   -- run an installed package: APP holds its folders, arg its words
  local dir = APPS .. '/' .. name
  APP = { name = name, dir = dir, data = DATA .. '/' .. name, restored = B.restored }   -- restored: reopened with the session
  mkdirs(APP.data)
  arg = table.pack(...)
  local f = try(loadfile(dir .. '/main.lua'))
  local old = package.path
  package.path = dir .. '/?.lua;' .. old
  local r = table.pack(pcall(f, ...))
  package.path = old
  if not r[1] then error(r[2], 0) end
  return table.unpack(r, 2, r.n)
end

-- bento.keep(args...): the session reopens this app with these words rather than the ones it was started with (which may
-- hold a password). Call it before opening the window.
function B.keep(...)
  local code = ('bento.app(%q'):format(APP.name)
  for _, a in ipairs({ ... }) do code = code .. (',%q'):format(a) end
  B._keep(code .. ')')
end

function B.notify(text) B._notify(APP and APP.name or 'Shell', tostring(text)) end   -- a notice on the top screen

function help() print([[
files:  ls [dir]  cd [dir]  pwd  cat f  cp a b  mv a b  rm f  mkdir d  rmdir d
apps:   open f  edit f  view f  files [dir]  run f.lua  launch f.3dsx  pkg  start app  (packages run by name)
bento:  boot (start BENTO at power-on)  bento.notify('done')  bento.clip()
shell:  clear  help  sleep(ms)   Up/Down history, Ctrl+C stops, Ctrl+V pastes, Ctrl+U/D scroll
Anything else is Lua 5.4: 2^10, os.date(), for i=1,3 do print(i) end]]) end
