-- pictures uploaded in the TFT editor (sim_main.cpp makes "logo" and "photo")
z2s.tft_page(1, {title = "Obrazy", blocks = {
  {id = "big",   type = "image", at = {1, 1, 2, 3}, src = "logo"},
  {id = "photo", type = "image", at = {3, 1, 2, 2}, src = "photo", title = "Zdjęcie", sub = "480 x 320"},
  {id = "small", type = "image", at = {3, 3, 1, 1}, src = "logo"},
  {id = "none",  type = "image", at = {4, 3, 1, 1}},
  {id = "late",  type = "image", at = {1, 4, 2, 1}, src = "later"},
  {id = "v",     type = "value", at = {3, 4, 2, 1}, title = "Obok obrazu", value = "21.4°C"},
}})
z2s.tft_page(2, {title = "Zdjęcie", blocks = {
  {id = "all", type = "image", at = {1, 1, 4, 4}, src = "photo"},
}})

z2s.on(z2s.GATEWAY, "tick1", function()
  z2s.tft_set(1, "big", {title = "Logo", sub = "z podpisem"})
  z2s.tft_set(1, "photo", {title = false, sub = false, align = "right", valign = "bottom"})
  z2s.tft_set(1, "small", {src = false})
end)

local function bad(what, t)
  local ok, err = pcall(z2s.tft_page, 1, {blocks = {t}})
  if ok then print("[ERR] accepted: " .. what) else print(what .. ": " .. err) end
end
bad("icon in an image", {id = "a", type = "image", at = {1, 1, 1, 1}, icon = "sun"})
bad("src is a table",   {id = "a", type = "image", at = {1, 1, 1, 1}, src = {}})
