-- life: Conway's Game of Life, drawn in the shell. Runs as long as you like without holding up the desktop.
--   life [generations]   (default 40; Ctrl+C stops)
local gens = tonumber(arg[1]) or 40
local W, H = math.min(bento.cols() - 1, 48), 14
math.randomseed(os.time())
local g = {}
for y = 1, H do
  g[y] = {}
  for x = 1, W do g[y][x] = math.random() < 0.3 end
end

for n = 1, gens do
  bento.clear()
  for y = 1, H do
    local row = {}
    for x = 1, W do row[x] = g[y][x] and '#' or '.' end
    print(table.concat(row))
  end
  print(('generation %d of %d   Ctrl+C stops'):format(n, gens))
  local nx = {}
  for y = 1, H do
    nx[y] = {}
    for x = 1, W do
      local c = 0
      for dy = -1, 1 do
        for dx = -1, 1 do
          if (dy ~= 0 or dx ~= 0) and g[(y + dy - 1) % H + 1][(x + dx - 1) % W + 1] then c = c + 1 end
        end
      end
      nx[y][x] = c == 3 or (c == 2 and g[y][x])
    end
  end
  g = nx
  sleep(120)
end
