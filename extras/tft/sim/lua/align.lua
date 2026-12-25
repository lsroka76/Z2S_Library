-- Alignment: align, title_align, value_align, sub_align, sub2_align, valign. Page 6; tick1 goes on.
local function values(a, va)
  local t = {
    {id = "wide", at = {1, 1, 2, 2}, title = "Imieniny", value = "24.12", sub = "Adama i Ewy", sub2 = "Wigilia"},
    {id = "icon", at = {3, 1, 2, 2}, title = "Salon", value = "21,5°", change = "+0.4", sub = "wilgotność 48%", icon = "sun"},
    {id = "tall", at = {1, 3, 1, 2}, title = "Moc", value = "840", sub = "W", icon = "bolt"},
    {id = "cell", at = {2, 3, 1, 1}, title = "Gaz", value = "1,2"},
    {id = "bare", at = {2, 4, 1, 1}, value = "ON"},
    {id = "row",  at = {3, 3, 2, 1}, title = "Bojler", value = "54°C", sub = "grzeje", icon = "water"},
    {id = "only", at = {3, 4, 2, 1}, value = "Wesołych Świąt", color = "green"}}
  for _, b in ipairs(t) do b.type, b.align, b.valign = "value", a, va end
  return t
end
local function own()
  return {
    {id = "a", type = "value", at = {1, 1, 4, 2}, title = "Czwartek", title_font = 22, title_align = "center", value = "24.12", value_align = "center",
     sub = "Imieniny: Adama, Ewy", sub_align = "center", sub2 = "tydzień 52", sub2_align = "right"},
    {id = "b", type = "value", at = {1, 3, 2, 2}, title = "Kurs EUR", change = "-0.3%", title_align = "center", value = "4,2731", value_align = "right", sub = "NBP", icon = "up"},
    {id = "c", type = "value", at = {3, 3, 2, 1}, value = "12:30", icon = "clock", align = "center"},
    {id = "d", type = "value", at = {3, 4, 2, 1}, value = "12:30", icon = "clock", value_align = "left", valign = "top"}}
end
local function texts(a, va)
  return {
    {id = "a", type = "text", at = {1, 1, 2, 4}, title = "Święta", align = a, valign = va, items = {
      {text = "Boże Narodzenie", color = "red"}, "Pierwszy dzień świąt, sklepy zamknięte w całym kraju", {text = "za 7 dni Nowy Rok", color = "blue"}}},
    {id = "b", type = "text", at = {3, 1, 2, 2}, align = a, valign = va, title_align = "center", title = "Czas", items = {{time = "18:00", text = "Wigilia"}, {time = "0:00", text = "Pasterka"}}},
    {id = "c", type = "list", at = {3, 3, 2, 2}, title = "Lista", title_align = a, valign = va, rows = {{"EUR", "4,27"}, {"USD", "3,64"}}}}
end
local days = {{title = "Wt", icon = "rain", value = "4°", value2 = "-1°", sub = "deszcz"}, {title = "Śr", icon = "sun", value = "6°", sub = "słońce"}}
local function rest(a, va)
  return {
    {id = "a", type = "cards", at = {1, 1, 2, 3}, title = "Pogoda", align = a, cards = days},
    {id = "b", type = "icon", at = {3, 1, 2, 2}, title = "Wiatr", icon = "wind:90", sub = "12 km/h", align = a, valign = va},
    {id = "c", type = "image", at = {3, 3, 2, 2}, title = "Obraz", src = "logo", sub = "podpis", align = a, valign = va},
    {id = "d", type = "value", at = {1, 4, 2, 1}, title = "Gaz", value = "1,2", sub = "m³", align = a}}
end
local pages = {values(), values("left", "top"), values("center", "center"), values("right", "bottom"), own(),
               texts(), texts("center", "center"), texts("right", "bottom"), rest(), rest("left", "top"), rest("center", "center"), rest("right", "bottom")}
local i = 0
z2s.on(z2s.GATEWAY, "tick1", function() i = i + 1 z2s.tft_page(6, {title = "Wyrównanie " .. i, blocks = pages[i]}) end)
for _, b in ipairs({{type = "value", align = "middle"}, {type = "value", valign = "left"}, {type = "text", align = 1}, {type = "chart", align = "center"},
                    {type = "list", align = "center"}, {type = "text", value_align = "center"}, {type = "cards", valign = "top"}}) do
  b.id, b.at = "x", {1, 1, 4, 4}
  local ok, err = pcall(z2s.tft_page, 6, {blocks = {b}})
  print(ok and "[ERR] accepted" or err)
end
-- z2s.tft_set(): false goes back to the default
z2s.tft_page(6, {blocks = {{id = "t", type = "text", at = {1, 1, 4, 4}, align = "right", items = {"x"}}}})
assert(z2s.tft_set(6, "t", {align = false, valign = "center"}))
