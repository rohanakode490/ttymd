if not vim.g.ttymd_no_maps then
  vim.keymap.set("n", "<leader>mp", "<Plug>(Ttymd)", { buffer = true, desc = "Markdown preview" })
end
