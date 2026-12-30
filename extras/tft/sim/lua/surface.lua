-- Page gap, tables with pad 0 and up to 24 x 18 cells (./z2s_tft_sim out surface)
local W, H = 24, 18
local C = {{"", bg = "#2B9EA1"}, {"", bg = "#CB8663"}, {"", bg = "#8F77C0"}}
local function rows(w, h, x0, y0)
  local r = {}
  for y = 1, h do
    r[y] = {}
    for x = 1, w do r[y][x] = C[(x + (x0 or 0) + y + (y0 or 0)) % 3 + 1] end
  end
  return r
end
local function cols(n) local c = {} for i = 1, n do c[i] = {width = 1} end return c end
local function tab(id, at, w, h, x0, y0)
  return {id = id, type = "table", at = at, columns = cols(w), rows = rows(w, h, x0, y0),
          lines = "none", pad = 0, border = false, radius = 0}
end
local function page(t) local ok, e = pcall(z2s.tft_page, 1, t) print("page", ok, e) return ok end

local small = not page{title = "One table", grid = 12, gap = 0, blocks = {tab("a", {1, 1, 12, 12}, W, H)}}
if small then return end
local step, frame = 0, 0
local function wave()                                  -- every 50 ms for 2 s
  frame = frame + 1
  if frame <= 40 then z2s.after(50, wave) end
  z2s.tft_set(1, "a", {rows = rows(W, H, frame)})
end
z2s.on(z2s.GATEWAY, "tick1", function()
  step = step + 1
  if step == 1 then                                    -- the same picture from six blocks
    local b = {}
    for i = 0, 5 do b[i + 1] = tab("t" .. i, {i % 3 * 4 + 1, i // 3 * 6 + 1, 4, 6}, 8, 9, i % 3 * 8, i // 3 * 9) end
    page{title = "Six tables", grid = 12, gap = 0, blocks = b}
  elseif step == 2 then                                -- border kept, title, lines
    local a, b = tab("a", {1, 1, 6, 12}, 12, 18), tab("b", {7, 1, 6, 6}, 12, 6)
    a.border, a.lines, b.title, b.border = "white", "all", "Title", "red"
    local t = {id = "c", type = "table", at = {7, 7, 6, 6}, pad = 0, rows = {{"Text", 1}, {"More", 2}}}
    page{title = "Gap 2", grid = 12, gap = 2, blocks = {a, b, t}}
  elseif step == 3 then
    page{title = "Gap 16", gap = 16, blocks = {tab("a", {1, 1, 2, 4}, 8, 9), {id = "t", type = "text", at = {3, 1, 2, 1}, items = {"Hello"}}}}
  elseif step == 4 then                                -- too much for the display's memory
    local b = {}
    for i = 0, 11 do b[i + 1] = tab("t" .. i, {i % 4 + 1, i // 4 + 1, 1, 1}, W, H) end
    page{title = "Twelve", blocks = b}
  elseif step == 5 then                                -- errors
    assert(not page{grid = 12, gap = 16, blocks = {tab("a", {1, 1, 1, 1}, 2, 2)}})
    assert(not page{gap = 17, blocks = {tab("a", {1, 1, 1, 1}, 2, 2)}})
    assert(not page{blocks = {{id = "a", type = "table", at = {1, 1, 4, 4}, rows = rows(25, 2)}}})
    assert(not page{blocks = {{id = "a", type = "text", at = {1, 1, 4, 4}, pad = 0, items = {"x"}}}})
    page{title = "One table", grid = 12, gap = 0, blocks = {tab("a", {1, 1, 12, 12}, W, H)}}
    z2s.tft_set(1, "a", {rows = rows(W, H, 1)})
  elseif step == 6 then
    wave()
  end
end)
z2s.on_tap(1, function(_, id, row, _, col) print("tap", id, row, col) end)
