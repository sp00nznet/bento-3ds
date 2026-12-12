-- todo: a to-do list, kept in APP.data (so updates keep it).
--   todo            the list
--   todo add <text> add a line
--   todo done <n>   cross off line n
--   todo clear      empty it
local file = APP.data .. '/todo.txt'
local items = {}
local f = io.open(file)
if f then
  for l in f:lines() do if l ~= '' then items[#items + 1] = l end end
  f:close()
end

local function save()   -- to .tmp first, so a full card never eats the list
  local o = assert(io.open(file .. '.tmp', 'w'))
  for _, l in ipairs(items) do assert(o:write(l, '\n')) end
  assert(o:close())
  os.remove(file)
  assert(os.rename(file .. '.tmp', file))
end

local cmd = arg[1]
if cmd == 'add' then
  local text = table.concat(arg, ' ', 2, arg.n)
  if text == '' then error('todo add <text>', 0) end
  items[#items + 1] = text
  save()
  print('added #' .. #items)
elseif cmd == 'done' then
  local n = tonumber(arg[2])
  if not n or not items[n] then error('todo done <number>', 0) end
  print('done: ' .. table.remove(items, n))
  save()
elseif cmd == 'clear' then
  items = {}
  save()
  print('cleared')
elseif cmd and cmd ~= 'list' then
  error('todo [add <text> | done <n> | clear]', 0)
end
if not cmd or cmd == 'list' then
  if #items == 0 then print('nothing to do') end
  for i, l in ipairs(items) do print(('%2d. %s'):format(i, l)) end
end
