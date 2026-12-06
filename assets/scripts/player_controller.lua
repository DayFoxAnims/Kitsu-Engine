-- PlayerController: movimiento básico por input map + propiedades de gameplay.

Properties = {
    moveSpeed = { type = "float", name = "Velocidad", value = 4.0, min = 0.0, max = 20.0, step = 0.1 },
    runMultiplier = { type = "float", name = "Multiplicador correr", value = 1.8, min = 1.0, max = 5.0, step = 0.1 },
    jumpHeight = { type = "float", name = "Altura salto", value = 1.2, min = 0.0, max = 10.0, step = 0.1 },
    gravity = { type = "float", name = "Gravedad", value = -9.8, min = -50.0, max = 0.0, step = 0.1 },
    tint = { type = "color", name = "Color", value = {0.2, 0.8, 0.3, 1.0} },
    mode = { type = "enum", name = "Modo", value = "Explorer", options = {"Explorer", "Debug", "Cinematic"} },
    canMove = { type = "bool", name = "Puede moverse", value = true },
    spawnOffset = { type = "vec3", name = "Offset spawn", value = {0, 0, 0} }
}

local velY = 0
local groundedY = nil

function on_create()
    local p = transform.get_position()
    if p then
        p.x = p.x + (self.spawnOffset[1] or 0)
        p.y = p.y + (self.spawnOffset[2] or 0)
        p.z = p.z + (self.spawnOffset[3] or 0)
        transform.set_position(p)
        groundedY = p.y
    end
    log.info("[PlayerController] modo=" .. tostring(self.mode) .. " speed=" .. tostring(self.moveSpeed))
end

function on_update(dt)
    if not self.canMove then return end
    local p = transform.get_position()
    if not p then return end

    local speed = self.moveSpeed or 4.0
    if input.action_down("Sprint") or input.action_down("Run") then
        speed = speed * (self.runMultiplier or 1.0)
    end

    local mx = input.axis("MoveX")
    local mz = input.axis("MoveY") -- si tu mapa usa MoveY para adelante/atrás
    if mx == 0 and input.action_down("MoveLeft") then mx = -1 end
    if mx == 0 and input.action_down("MoveRight") then mx = 1 end
    if mz == 0 and input.action_down("MoveForward") then mz = -1 end
    if mz == 0 and input.action_down("MoveBackward") then mz = 1 end

    p.x = p.x + mx * speed * dt
    p.z = p.z + mz * speed * dt

    -- salto simple
    if groundedY == nil then groundedY = p.y end
    if (input.action_pressed("Jump") or input.action_pressed("Accept")) and math.abs(p.y - groundedY) < 0.001 then
        local g = self.gravity or -9.8
        velY = math.sqrt(math.max(0, -2.0 * g * (self.jumpHeight or 1.0)))
    end
    velY = velY + (self.gravity or -9.8) * dt
    p.y = p.y + velY * dt
    if p.y < groundedY then p.y = groundedY; velY = 0 end

    transform.set_position(p)
end
