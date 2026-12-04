-- octoquill: write in a GitHub repo with no signal. Octoquill for the 3DS: s copies a repo's text files to the SD
-- card, you edit them there (in BENTO's editor), c commits one, and the commit waits in an outbox until it can go.
--   octoquill [folder]      (default: sdmc:/octoquill)
-- In <folder>: token, one line, a GitHub token that can write the repos (fine-grained: Contents read and write);
-- repos.txt, a repo a line: owner/name [branch]. a adds one.
-- Repos: A opens one, a adds one, s syncs them all. Files: A edits, c commits (asks a message), n makes a file,
-- s syncs (sends the outbox, then fetches what changed on GitHub), B up a folder. A commit GitHub refused because
-- the file changed there too waits as a conflict: o commits yours over it, t takes theirs (yours kept as NAME.mine).
-- Marks: * changed here, ^ waiting to go, ! conflict.
local ROOT = bento.abs(arg[1] or 'sdmc:/octoquill'):gsub('/$', '')
local API = 'https://api.github.com'
local w = bento.window('Octoquill', 400, 228)
if not bento.isdir(ROOT) then bento.mkdir(ROOT) end
do local f = io.open(ROOT .. '/api') if f then API = (f:read('a') or ''):match('%S+') or API f:close() end end   -- another server (a test's)

local TEXT = { md = 1, markdown = 1, txt = 1, text = 1, rst = 1, org = 1, fountain = 1, tex = 1, adoc = 1, csv = 1,
  json = 1, yml = 1, yaml = 1, toml = 1, ini = 1, html = 1, css = 1, lua = 1, py = 1, js = 1, c = 1, h = 1, sh = 1 }
local function is_text(path) local e = path:match('%.([%w]+)$') return (e and TEXT[e:lower()]) or not path:match('[^/]%.[^/]*$') end
local function read(p) local f = io.open(p, 'rb') if not f then return nil end local s = f:read('a') f:close() return s end
local function write(p, s) local f = io.open(p .. '.tmp', 'wb') if not f then return false end f:write(s) f:close() os.remove(p) return os.rename(p .. '.tmp', p) end
local function mkdirs(p) local at = '' for part in p:gmatch('[^/]+') do at = at == '' and part or at .. '/' .. part if not bento.isdir(at) then bento.mkdir(at) end end end
local function words(s) local n = 0 for _ in s:gmatch('%S+') do n = n + 1 end return n end

-- ---- JSON, as little as GitHub's answers need: a string field, unescaped
local ESC = { n = '\n', t = '\t', r = '\r', b = '\b', f = '\f' }
local function jstr(s, key)
  local _, b = (s or ''):find('"' .. key .. '"%s*:%s*"')
  if not b then return nil end
  local out, i = {}, b + 1
  while true do
    local c = s:sub(i, i)
    if c == '"' or c == '' then break end
    if c == '\\' then
      local n = s:sub(i + 1, i + 1)
      if n == 'u' then out[#out + 1] = utf8.char(tonumber(s:sub(i + 2, i + 5), 16) or 63) i = i + 6
      else out[#out + 1] = ESC[n] or n i = i + 2 end
    else out[#out + 1] = c i = i + 1 end
  end
  return table.concat(out)
end
local function json(s) return '"' .. s:gsub('[%c"\\]', function(c) return ({ ['"'] = '\\"', ['\\'] = '\\\\', ['\n'] = '\\n', ['\t'] = '\\t', ['\r'] = '\\r' })[c] or ('\\u%04x'):format(c:byte()) end) .. '"' end
local function urlpath(p) return (p:gsub('[^%w%-%._~/]', function(c) return ('%%%02X'):format(c:byte()) end)) end

-- ---- GitHub
local token = (read(ROOT .. '/token') or ''):match('%S+')
local function gh(method, path, body, accept)
  if not token then return nil, 'no token: put one in ' .. ROOT .. '/token' end
  local status, text = bento.http(method, API .. path, { Authorization = 'Bearer ' .. token,
    Accept = accept or 'application/vnd.github+json', ['X-GitHub-Api-Version'] = '2022-11-28',
    ['Content-Type'] = body and 'application/json' or nil }, body)
  if not status then return nil, text end
  return status, text
end
local function why(status, text) return ('HTTP %s%s'):format(status, jstr(text, 'message') and ': ' .. jstr(text, 'message') or '') end

-- ---- a repo on the card: <ROOT>/<owner>/<name>/ the files, .oq/index (path \t sha), .oq/base/ what GitHub has
local repos = {}   -- { name = 'owner/repo', branch, dir }
local function load_repos()
  repos = {}
  for l in (read(ROOT .. '/repos.txt') or ''):gmatch('[^\r\n]+') do
    local name, branch = l:match('^%s*([%w%-%._]+/[%w%-%._]+)%s*(%S*)')
    if name then repos[#repos + 1] = { name = name, branch = branch ~= '' and branch or nil, dir = ROOT .. '/' .. name } end
  end
end
local function index_of(r)
  local idx = {}
  for l in (read(r.dir .. '/.oq/index') or ''):gmatch('[^\r\n]+') do local p, sha = l:match('^(.-)\t(%x+)$') if p then idx[p] = sha end end
  return idx
end
local function save_index(r, idx)
  local t = {}
  for p, sha in pairs(idx) do t[#t + 1] = p .. '\t' .. sha .. '\n' end
  table.sort(t)
  mkdirs(r.dir .. '/.oq')
  write(r.dir .. '/.oq/index', table.concat(t))
end

-- ---- the outbox: repo \t branch \t path \t base sha (or -) \t queued|conflict \t message
local OUTBOX = ROOT .. '/outbox.txt'
local outbox = {}
local function load_outbox()
  outbox = {}
  for l in (read(OUTBOX) or ''):gmatch('[^\r\n]+') do
    local repo, branch, path, sha, state, msg = l:match('^(.-)\t(.-)\t(.-)\t(.-)\t(.-)\t(.*)$')
    if repo then outbox[#outbox + 1] = { repo = repo, branch = branch, path = path, sha = sha, state = state, msg = msg } end
  end
end
local function save_outbox()
  local t = {}
  for _, e in ipairs(outbox) do t[#t + 1] = table.concat({ e.repo, e.branch, e.path, e.sha, e.state, (e.msg:gsub('[\t\r\n]', ' ')) }, '\t') .. '\n' end
  write(OUTBOX, table.concat(t))
end
local function queued(r, path) for i, e in ipairs(outbox) do if e.repo == r.name and e.path == path then return e, i end end end

local function branch_of(r)   -- the one in repos.txt, else the repo's default (asked once, kept in .oq/branch)
  if r.branch then return r.branch end
  r.branch = (read(r.dir .. '/.oq/branch') or ''):match('%S+')
  if r.branch then return r.branch end
  local status, text = gh('GET', '/repos/' .. r.name)
  if status ~= 200 then return nil, status and why(status, text) or text end
  r.branch = jstr(text, 'default_branch')
  mkdirs(r.dir .. '/.oq')
  write(r.dir .. '/.oq/branch', r.branch .. '\n')
  return r.branch
end

-- send one queued commit; true when it landed, false and why when not (a conflict stays, marked)
local function send(e)
  local r
  for _, x in ipairs(repos) do if x.name == e.repo then r = x end end
  if not r then return false, e.repo .. ' is not in repos.txt' end
  local text = read(r.dir .. '/' .. e.path)
  if not text then return false, "can't read " .. e.path end
  if e.branch == '' then
    local b, err = branch_of(r)
    if not b then return false, err end
    e.branch = b
  end
  local body = '{"message":' .. json(e.msg) .. ',"content":"' .. bento.base64(text) .. '","branch":' .. json(e.branch)
    .. (e.sha ~= '-' and ',"sha":"' .. e.sha .. '"' or '') .. '}'
  local status, answer = gh('PUT', '/repos/' .. e.repo .. '/contents/' .. urlpath(e.path), body)
  if not status then return false, answer end
  if status == 409 or status == 422 then e.state = 'conflict' save_outbox() return false, e.path .. ' changed on GitHub too: o commits yours over it, t takes theirs' end
  if status ~= 200 and status ~= 201 then return false, why(status, answer) end
  local sha = jstr(answer:match('"content"%s*:%s*(%b{})') or '', 'sha')
  local idx = index_of(r)
  idx[e.path] = sha
  save_index(r, idx)
  local base = r.dir .. '/.oq/base/' .. e.path
  mkdirs(base:match('^(.*)/'))
  write(base, text)
  return true
end

local function drain()   -- oldest first; stop at the first that can't go (no signal for one is none for the next)
  local sent = 0
  local i = 1
  while outbox[i] do
    local e = outbox[i]
    if e.state == 'conflict' then i = i + 1
    else
      w:status('sending ' .. e.path .. '...')
      local ok, err = send(e)
      if ok then table.remove(outbox, i) save_outbox() sent = sent + 1
      else return sent, err end
    end
  end
  return sent
end

local function fetch_file(r, path, branch)
  local status, text = gh('GET', '/repos/' .. r.name .. '/contents/' .. urlpath(path) .. '?ref=' .. urlpath(branch), nil, 'application/vnd.github.raw')
  if status ~= 200 then return nil, status and why(status, text) or text end
  return text
end

local function changed_here(r, path)   -- differs from what GitHub had
  local here, base = read(r.dir .. '/' .. path), read(r.dir .. '/.oq/base/' .. path)
  return here ~= nil and here ~= base
end

local function sync(r)   -- the outbox first, then whatever changed on GitHub that hasn't changed here
  local branch, err = branch_of(r)
  if not branch then return false, r.name .. ': ' .. tostring(err) end
  local sent, why_not = drain()
  if why_not then return false, why_not end
  w:status(r.name .. ': listing...')
  local status, text = gh('GET', '/repos/' .. r.name .. '/git/trees/' .. urlpath(branch) .. '?recursive=1')
  if status ~= 200 then return false, r.name .. ': ' .. (status and why(status, text) or text) end
  local idx = index_of(r)
  local got, kept, skipped = 0, 0, 0
  local list = text:match('"tree"%s*:%s*(%b[])') or ''
  for obj in list:gmatch('%b{}') do
    local path, kind, sha, size = jstr(obj, 'path'), jstr(obj, 'type'), jstr(obj, 'sha'), tonumber(obj:match('"size"%s*:%s*(%d+)')) or 0
    if kind == 'blob' and path and not path:match('^%.') and not path:match('/%.') then
      if not is_text(path) or size > 1024 * 1024 then skipped = skipped + 1
      elseif idx[path] ~= sha or not read(r.dir .. '/' .. path) then
        if queued(r, path) or (idx[path] and changed_here(r, path)) then kept = kept + 1   -- yours waits; t or o decides
        else
          w:status(('%s: %s...'):format(r.name, path))
          local body, ferr = fetch_file(r, path, branch)
          if not body then return false, path .. ': ' .. ferr end
          mkdirs((r.dir .. '/' .. path):match('^(.*)/'))
          mkdirs((r.dir .. '/.oq/base/' .. path):match('^(.*)/'))
          write(r.dir .. '/' .. path, body)
          write(r.dir .. '/.oq/base/' .. path, body)
          idx[path] = sha
          got = got + 1
        end
      end
    end
  end
  save_index(r, idx)
  return true, ('%s: %d sent, %d fetched%s%s'):format(r.name, sent, got, kept > 0 and (', %d changed on both sides'):format(kept) or '',
    skipped > 0 and (', %d not text'):format(skipped) or '')
end

-- ---- the screen
local view, repo, folder = 'repos', nil, ''   -- folder: '' or 'a/b/' inside the repo
local items = {}
local editing   -- a file opened in the editor: its marks change as it's saved

local function mark(r, path)
  local q = queued(r, path)
  if q and q.state == 'conflict' then return '!' end
  if q then return '^' end
  if changed_here(r, path) then return '*' end
  return ' '
end

local function paint(pick)
  w:clear()
  items = {}
  if view == 'repos' then
    w:title('Octoquill - ' .. ROOT)
    for _, r in ipairs(repos) do
      local n = 0
      for _, e in ipairs(outbox) do if e.repo == r.name then n = n + 1 end end
      items[#items + 1] = { repo = r }
      w:add(r.name .. (r.branch and ' (' .. r.branch .. ')' or '') .. (bento.isdir(r.dir) and '' or '  (not synced: s)') .. (n > 0 and ('  %d waiting'):format(n) or ''), 'link')
    end
    if #repos == 0 then w:add('No repos. a adds one (owner/name), or list them in ' .. ROOT .. '/repos.txt.', 'dim') end
  else
    w:title(repo.name .. '/' .. folder)
    local names = bento.dir(repo.dir .. '/' .. folder) or {}
    table.sort(names, function(a, b)
      local da, db = a:sub(-1) == '/', b:sub(-1) == '/'
      if da ~= db then return da end
      return a:lower() < b:lower()
    end)
    for _, n in ipairs(names) do
      if n:sub(1, 1) ~= '.' and not n:match('%.tmp$') then
        if n:sub(-1) == '/' then items[#items + 1] = { dir = folder .. n } w:add(n, 'link')
        elseif is_text(n) then
          local path = folder .. n
          items[#items + 1] = { path = path }
          local m = mark(repo, path)
          w:add(m .. ' ' .. n, m == '!' and 'alert' or m ~= ' ' and 'sel' or nil)
        end
      end
    end
    if #items == 0 then w:add(bento.isdir(repo.dir) and 'Nothing here.' or 'Not on the card yet: s syncs it.', 'dim') end
  end
  local sel = 1
  for i, it in ipairs(items) do if pick and (it.path == pick or it.dir == pick or it.repo == pick) then sel = i end end
  w:select(#items > 0 and sel or 0)
end

local function about()
  local it = items[w:select()]
  if view == 'repos' then w:status('A opens   s syncs all   a adds a repo') return end
  if not it or it.dir then w:status('A opens   n new file   s syncs   B up') return end
  local q = queued(repo, it.path)
  local text = read(repo.dir .. '/' .. it.path) or ''
  local bits = { ('%d words'):format(words(text)) }
  if q and q.state == 'conflict' then bits[#bits + 1] = 'conflict: o yours over it, t theirs'
  elseif q then bits[#bits + 1] = 'waiting to go: s sends it'
  elseif changed_here(repo, it.path) then bits[#bits + 1] = 'changed: c commits'
  else bits[#bits + 1] = 'A edits' end
  w:status(table.concat(bits, '   '))
end

local function say(ok, msg) if msg then w:status((ok and '' or 'not sent: ') .. msg) end end

local function commit(path)
  local default = 'Update ' .. path:match('[^/]+$')
  local msg = w:input('commit message (' .. default .. '): ')
  if msg == nil then return end
  if msg == '' then msg = default end
  local branch = branch_of(repo)
  branch = branch or ''   -- offline and never asked: found out when it's sent
  local e = queued(repo, path)
  local idx = index_of(repo)
  if e then e.msg, e.state = msg, e.state   -- the same file again: the queued commit takes the newer words
  else outbox[#outbox + 1] = { repo = repo.name, branch = branch, path = path, sha = idx[path] or '-', state = 'queued', msg = msg } end
  save_outbox()
  local sent, why_not = drain()
  paint(path)
  if why_not then w:status('queued; it goes when it can (' .. why_not .. ')')
  else w:status(sent > 0 and 'committed: ' .. msg or 'queued') end
end

local function resolve(path, how)
  local e, i = queued(repo, path)
  if not e or e.state ~= 'conflict' then return end
  local branch = e.branch
  if how == 'o' then   -- yours, on top of whatever is there now
    local status, text = gh('GET', '/repos/' .. repo.name .. '/contents/' .. urlpath(path) .. '?ref=' .. urlpath(branch))
    if status == 200 then e.sha = jstr(text, 'sha') elseif status == 404 then e.sha = '-' else say(false, status and why(status, text) or text) return end
    e.state = 'queued'
    save_outbox()
    local _, why_not = drain()
    say(not why_not, why_not or 'committed over it')
  else   -- theirs: yours goes to NAME.mine, GitHub's takes its place
    local body, err = fetch_file(repo, path, branch)
    if not body then say(false, err) return end
    write(repo.dir .. '/' .. path .. '.mine', read(repo.dir .. '/' .. path) or '')
    local status, text = gh('GET', '/repos/' .. repo.name .. '/contents/' .. urlpath(path) .. '?ref=' .. urlpath(branch))
    local idx = index_of(repo)
    idx[path] = status == 200 and jstr(text, 'sha') or idx[path]
    save_index(repo, idx)
    write(repo.dir .. '/' .. path, body)
    mkdirs((repo.dir .. '/.oq/base/' .. path):match('^(.*)/'))
    write(repo.dir .. '/.oq/base/' .. path, body)
    table.remove(outbox, i)
    save_outbox()
    w:status('took theirs; yours is ' .. path:match('[^/]+$') .. '.mine')
  end
  paint(path)
end

-- ---- start
load_repos()
load_outbox()
paint()
about()

local tick = 0
while true do
  local k, why_closed = w:wait(1000)
  if why_closed == 'closed' then break end
  local i = w:select()
  local it = items[i]
  if k == 'up' and i > 1 then w:select(i - 1)
  elseif k == 'down' and i < #items then w:select(i + 1)
  elseif k == 'q' then w:close() break
  elseif view == 'repos' then
    if k == 'enter' and it then view, repo, folder = 'files', it.repo, '' paint()
    elseif k == 's' then
      local msgs = {}
      for _, r in ipairs(repos) do local ok, m = sync(r) msgs[#msgs + 1] = m if not ok then break end end
      paint(it and it.repo)
      w:status(table.concat(msgs, '; '))
    elseif k == 'a' then
      local name = w:input('repo (owner/name [branch]): ')
      if name and name:match('^%s*[%w%-%._]+/[%w%-%._]+') then
        local f = io.open(ROOT .. '/repos.txt', 'a')
        if f then f:write(name, '\n') f:close() end
        load_repos()
        paint()
      end
    end
    if k ~= 's' then about() end
  else
    if k == 'enter' and it and it.dir then folder = it.dir paint()
    elseif k == 'enter' and it then editing = it.path bento.edit(repo.dir .. '/' .. it.path)
    elseif k == 'back' then
      if folder ~= '' then local up = folder:match('^(.*/)[^/]+/$') or '' local was = folder folder = up paint(was)
      else view = 'repos' paint(repo) end
    elseif k == 'c' and it and it.path then
      if changed_here(repo, it.path) or queued(repo, it.path) then commit(it.path) else w:status('nothing changed in ' .. it.path) end
    elseif k == 'n' then
      local name = w:input('new file: ' .. folder)
      if name and name:match('%S') then
        local path = folder .. name
        mkdirs((repo.dir .. '/' .. path):match('^(.*)/'))
        if not read(repo.dir .. '/' .. path) then write(repo.dir .. '/' .. path, '') end
        paint(path)
        editing = path
        bento.edit(repo.dir .. '/' .. path)
      end
    elseif k == 's' then
      local ok, m = sync(repo)
      paint(it and (it.path or it.dir))
      say(ok, m)
    elseif (k == 'o' or k == 't') and it and it.path then resolve(it.path, k)
    end
    if k and k ~= 's' and k ~= 'c' and k ~= 'o' and k ~= 't' then about() end
  end
  tick = tick + 1
  if not k and editing and view == 'files' and tick % 3 == 0 then   -- the editor may have saved: marks again
    local sel = items[w:select()]
    paint(sel and (sel.path or sel.dir))
    about()
  end
end
