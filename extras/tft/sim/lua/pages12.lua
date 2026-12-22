-- Twelve pages at once: the page list, and taps on pages above 7
for p = 1, 12 do
  z2s.tft_page(p, {title = p % 5 == 0 and "Bardzo długi tytuł strony" or "Strona " .. p, blocks = {
    {id = "v", type = "value", at = {1, 1, 4, 4}, title = "Strona", value = p},
  }})
end
z2s.on_tap(function(page, id)
  z2s.tft_set(page, id, {sub = "dotknięto strony " .. page})
end)
print("page 13:", pcall(z2s.tft_page, 13, {title = "x", blocks = {}}))
