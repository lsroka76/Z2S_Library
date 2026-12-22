-- The four font sizes of a text block. Page 4; tick1 goes to the next size.
local items = {
  {time = "20:10", text = "Śnieżyca na południu kraju: zamknięte trzy przejścia graniczne, kierowcy czekają nawet 6 godzin", color = "amber"},
  {time = "19:42", text = "„Cytat” – rząd przyjął projekt… budżet 12 mld €"},
  {time = "18:55", text = "Skoki narciarskie: drugie miejsce w drużynie"},
  {time = "18:20", text = "Zażółć gęślą jaźń: ceny prądu od stycznia bez zmian, taryfa nocna dłuższa o godzinę"},
  "Wiersz bez godziny",
  "Ostatni wiersz",
}
z2s.tft_page(4, {title = "Wiadomości", blocks = {
  {id = "news", type = "text", at = {1, 1, 4, 4}, font = 14, items = items},
}})
local sizes, i = {16, 22, 28, false}, 0
z2s.on(z2s.GATEWAY, "tick1", function()
  i = i + 1
  z2s.tft_set(4, "news", {font = sizes[i]})
  z2s.tft_set(4, "news", {items = items})      -- new items keep the font
end)
