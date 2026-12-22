-- Block appearance: title_color, title_font, font, gap. Page 6; tick1 goes on.
local news = {
  {time = "14:35", text = "Sejm przyjął budżet na przyszły rok"}, {time = "13:10", text = "Pierwszy śnieg w Tatrach, szlaki otwarte"},
  {time = "12:02", text = "Kurs euro najniższy od miesiąca"}, {time = "11:40", text = "Nowa linia tramwajowa ruszy w styczniu"}}
local rows = {{"EUR", "4,2731", color = "green"}, {"USD", "3,6420", color = "red"}, {"CHF", "4,51"}, {"GBP", "5,12"}, {"CZK", "0,17"}}
local days = {{title = "Wt", icon = "rain", value = "4°", value2 = "-1°"}, {title = "Śr", icon = "sun", value = "6°", value2 = "0°"},
              {title = "Cz", icon = "snow", value = "-2°", value2 = "-9°"}}
local plain = {{title = "L1", value = "231 V"}, {title = "L2", value = "229 V"}}
local function text(gap, font)
  return {{id = "t", type = "text", at = {1, 1, 4, 4}, title = "Polska", title_color = "blue", title_font = 16, font = font, gap = gap, items = news}}
end
local function lists(font)
  return {{id = "a", type = "list", at = {1, 1, 2, 2}, title = "Kursy", title_color = "amber", font = font, rows = rows},
          {id = "b", type = "list", at = {3, 1, 2, 4}, font = font, rows = rows},
          {id = "c", type = "list", at = {1, 3, 2, 2}, title = "Kursy", title_font = 22, font = font, rows = rows}}
end
local function cards(font, tf)
  return {{id = "a", type = "cards", at = {1, 1, 4, 2}, title = "Pogoda", title_color = "teal", title_font = tf, font = font, cards = days},
          {id = "b", type = "cards", at = {1, 3, 2, 1}, font = font, cards = plain},
          {id = "c", type = "cards", at = {3, 3, 2, 2}, font = font, cards = plain},
          {id = "d", type = "icon", at = {1, 4, 1, 1}, title = "Wiatr", title_color = "pink", icon = "wind:90"}}
end
local function values(font, tf)
  local t = {{id = "a", at = {1, 1, 2, 2}, value = "21,5°", sub = "Salon"}, {id = "b", at = {3, 1, 1, 2}, value = "48%"},
             {id = "c", at = {4, 1, 1, 1}, value = "62"}, {id = "d", at = {1, 3, 2, 1}, value = "54°C", sub = "grzeje", icon = "water"},
             {id = "e", at = {4, 2, 1, 1}, value = "ON"}, {id = "f", at = {3, 3, 2, 1}, value = "1013"}}
  for i, b in ipairs(t) do
    b.type, b.title, b.title_color, b.title_font, b.font = "value", i < 6 and "Tytuł" or nil, "violet", tf, font
  end
  t[7] = {id = "g", type = "chart", at = {1, 4, 4, 1}, title = "Moc", title_color = "green", title_font = tf, note = "teraz", series = {{name = "W", data = {1, 4, 2}}}}
  return t
end
local pages = {text(0), text(6), text(20, 14), lists(14), lists(16), lists(22), lists(28), cards(), cards(14, 14), cards(22, 16), cards(28, 22),
               values(), values(14, 14), values(22, 16), values(48, 22), values(28)}
local i = 0
z2s.on(z2s.GATEWAY, "tick1", function() i = i + 1 z2s.tft_page(6, {title = "Wygląd " .. i, blocks = pages[i]}) end)
for _, b in ipairs({{type = "text", gap = 21}, {type = "text", gap = "x"}, {type = "list", font = 48}, {type = "value", font = 20},
                    {type = "chart", font = 14}, {type = "list", title_font = 28}, {type = "cards", title_color = "sky"}, {type = "list", gap = 2}}) do
  b.id, b.at = "x", {1, 1, 4, 4}
  local ok, err = pcall(z2s.tft_page, 6, {blocks = {b}})
  print(ok and "[ERR] accepted" or err)
end
