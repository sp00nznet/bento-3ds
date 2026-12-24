-- irc: a small IRC client in its own window (plain text, no TLS: use a server's port 6667).
--   irc [server [port [nick [#channel]]]]    (what you give is remembered for next time)
-- Type and Enter to talk in the channel. /join #c, /msg nick text, /me action, /nick new, /quit [why];
-- any other /command goes to the server as it is.
math.randomseed(os.time())
local cfgf = APP.data .. '/irc.cfg'
local cfg = { server = 'irc.libera.chat', port = '6667', nick = 'bento' .. math.random(1000, 9999), channel = '#bento' }
local f = io.open(cfgf)
if f then
  for l in f:lines() do local k, v = l:match('^(%w+)=(.*)$') if k then cfg[k] = v end end
  f:close()
end
cfg.server, cfg.port = arg[1] or cfg.server, arg[2] or cfg.port
cfg.nick, cfg.channel = arg[3] or cfg.nick, arg[4] or cfg.channel
local o = io.open(cfgf, 'w')
if o then for _, k in ipairs({ 'server', 'port', 'nick', 'channel' }) do o:write(k, '=', cfg[k], '\n') end o:close() end

local w = bento.window('IRC - ' .. cfg.server, 320, 200)
w:follow(true)
local function say(s, color) w:add(os.date('%H:%M ') .. s, color) end
say('connecting to ' .. cfg.server .. ':' .. cfg.port .. '...', 'dim')
local c, err = bento.tcp(cfg.server, tonumber(cfg.port))
if not c then say(err, 'alert') w:status('not connected') return end
local function send(s) c:send(s .. '\r\n') end
send('NICK ' .. cfg.nick)
send('USER ' .. cfg.nick .. ' 0 * :BENTO on a 3DS')
local target = cfg.channel   -- where plain lines go
w:prompt(target .. '> ')
w:status(cfg.nick .. ' on ' .. cfg.server)

local function handle(line)
  local prefix, cmd, rest = line:match('^:(%S+) (%S+) ?(.*)$')
  if not prefix then cmd, rest = line:match('^(%S+) ?(.*)$') end
  if not cmd then return end
  local who = prefix and prefix:match('^([^!]+)') or ''
  local text = rest:match(' :(.*)$') or rest:match('^:(.*)$') or ''
  if cmd == 'PING' then send('PONG ' .. rest)
  elseif cmd == '001' then
    say('connected as ' .. cfg.nick, 'dim')
    if target ~= '' then send('JOIN ' .. target) end
  elseif cmd == 'PRIVMSG' then
    local to = rest:match('^(%S+)') or ''
    local act = text:match('^\1ACTION (.*)\1$')
    if act then say('* ' .. who .. ' ' .. act, 'link')
    else say((to:sub(1, 1) == '#' and '' or '[pm] ') .. '<' .. who .. '> ' .. text) end
    if bento.notify and not w:focused() and (to:sub(1, 1) ~= '#' or text:lower():find(cfg.nick:lower(), 1, true)) then   -- to you, and you're elsewhere (0.10)
      bento.notify('<' .. who .. '> ' .. (act or text))
    end
  elseif cmd == 'JOIN' then say(who .. ' joined ' .. (rest:match('^:?(%S+)') or ''), 'dim')
  elseif cmd == 'PART' or cmd == 'QUIT' then say(who .. ' left', 'dim')
  elseif cmd == 'NICK' then
    say(who .. ' is now ' .. text, 'dim')
    if who == cfg.nick then cfg.nick = text w:status(cfg.nick .. ' on ' .. cfg.server) end
  elseif cmd == '433' then
    cfg.nick = cfg.nick .. '_'
    send('NICK ' .. cfg.nick)
    say('nick taken, trying ' .. cfg.nick, 'dim')
  elseif cmd == 'NOTICE' then say('-' .. who .. '- ' .. text, 'dim')
  elseif cmd:match('^%d%d%d$') and text ~= '' then say(text, 'dim')
  end
end

local function typed(t)
  if t == '' then return end
  local verb, args = t:match('^/(%S+) ?(.*)$')
  if not verb then
    if target == '' then say('join a channel first: /join #name', 'alert') return end
    send('PRIVMSG ' .. target .. ' :' .. t)
    say('<' .. cfg.nick .. '> ' .. t)
    return
  end
  verb = verb:lower()
  if verb == 'join' then
    send('JOIN ' .. args)
    target = args:match('^(%S+)') or target
    w:prompt(target .. '> ')
  elseif verb == 'msg' then
    local to, m = args:match('^(%S+) (.*)$')
    if to then send('PRIVMSG ' .. to .. ' :' .. m) say('-> ' .. to .. ': ' .. m) end
  elseif verb == 'me' then
    send('PRIVMSG ' .. target .. ' :\1ACTION ' .. args .. '\1')
    say('* ' .. cfg.nick .. ' ' .. args, 'link')
  elseif verb == 'nick' then send('NICK ' .. args)
  elseif verb == 'quit' then
    send('QUIT :' .. (args ~= '' and args or 'BENTO'))
    return 'quit'
  else send(verb:upper() .. ' ' .. args) end
end

local buf = ''
while true do
  local d = c:recv(0)
  if not d then say('disconnected', 'alert') w:status('disconnected') break end
  buf = buf .. d
  while true do
    local l, r = buf:match('^(.-)\r?\n(.*)$')
    if not l then break end
    buf = r
    handle(l)
  end
  local ev, t = w:wait(50)
  if ev == nil and t == 'closed' then send('QUIT :BENTO') break end
  if ev == 'line' and typed(t) == 'quit' then break end
end
c:close()
w:prompt(nil)
