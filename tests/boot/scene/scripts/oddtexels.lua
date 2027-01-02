-- Sprites of the three cells of the sheet: as they are, flipped one way, the other way and both ways.
function onCreate(self)
    for row = 0, 3 do
        for cell = 0, 2 do
            local s = Sprite.Create("cells")
            Sprite.SetFrame(s, cell)
            Sprite.SetFlip(s, row % 2 == 1, row >= 2)
            Sprite.SetPos(s, 20 + 20 * cell, 40 + 20 * row)
        end
    end
end
