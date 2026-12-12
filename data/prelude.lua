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
  print(e.name .. ' ' .. e.ver .. ' installed. Type ' .. e.name .. ' to run it.')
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
    print('removed ' .. name .. ' (its data in ' .. DATA .. '/' .. name .. ' stays)')
  elseif cmd == 'installed' then
    for _, n in ipairs(local_apps()) do print(('%-10s %s'):format(n, installed(n))) end
  else
    error('pkg [list|install <name>|update|remove <name>|installed]', 0)
  end
end

function start(...) B.start(table.concat({ ... }, ' ')) end   -- run a line in the background (start irc)

-- the Apps tile: installed packages in a window; A starts one (in the background) and closes this
function apps()
  local w = B.window('Apps', 260, 160)
  local list = local_apps()
  for _, n in ipairs(list) do
    local f, about = io.open(APPS .. '/' .. n .. '/ABOUT'), ''
    if f then about = f:read('l') or '' f:close() end
    w:add(('%-9s %s'):format(n, about), 'link')
  end
  if #list == 0 then w:add('No packages yet. Packages in the menu finds some.', 'dim') w:status('X closes') end
  if #list > 0 then w:select(1) w:status('A starts it   B closes') end
  while true do
    local k = w:wait()
    if k == nil or k == 'back' then w:close() return end
    local i = w:select()
    if k == 'up' and i > 1 then w:select(i - 1)
    elseif k == 'down' and i < #list then w:select(i + 1)
    elseif k == 'enter' and list[i] then B.start(list[i]) w:close() return end
  end
end

function B.app(name, ...)   -- run an installed package: APP holds its folders, arg its words
  local dir = APPS .. '/' .. name
  APP = { name = name, dir = dir, data = DATA .. '/' .. name }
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

function help() print([[
files:  ls [dir]  cd [dir]  pwd  cat f  cp a b  mv a b  rm f  mkdir d  rmdir d
apps:   edit f  view f  files [dir]  run f.lua  launch f.3dsx  pkg  apps  start app  (packages run by name)
shell:  clear  help  sleep(ms)   Up/Down history, Ctrl+C stops, Ctrl+U/D scroll
Anything else is Lua 5.4: 2^10, os.date(), for i=1,3 do print(i) end]]) end
