-- Rotator: gira y hace flotar una entidad.
-- Variables expuestas en ScriptComponent (editables por instancia).

Properties = {
    speed = { type = "float", name = "Velocidad giro", value = 90.0, min = -360.0, max = 360.0, step = 1.0, tooltip = "Grados por segundo" },
    axis = { type = "vec3", name = "Eje", value = {0, 1, 0} },
    amplitude = { type = "float", name = "Amplitud flotación", value = 0.25, min = 0.0, max = 5.0, step = 0.01 },
    frequency = { type = "float", name = "Frecuencia", value = 1.5, min = 0.0, max = 10.0, step = 0.01 },
    enabledMove = { type = "bool", name = "Flotar", value = true },
    label = { type = "string", name = "Etiqueta", value = "Rotator" }
}

local t = 0
local baseY = nil

function on_create()
    local p = transform.get_position()
    if p then baseY = p.y end
    log.info("[Rotator] on_create en " .. (entity.name() or "?") .. " label=" .. tostring(self.label))
end

function on_update(dt)
    t = t + dt

    local p = transform.get_position()
    if p then
        -- Rotación simple en Y mediante escala/pos no disponible; demostramos movimiento.
        -- (API de rotación se puede añadir; aquí usamos translate/posición para ejemplo claro)
        if self.enabledMove and baseY then
            p.y = baseY + math.sin(t * (self.frequency or 1.0)) * (self.amplitude or 0.0)
            transform.set_position(p)
        end
    end

    -- Mover ligeramente en X según speed para mostrar uso de variable
    local s = (self.speed or 0.0) / 90.0
    transform.translate({ x = s * dt * 0.2, y = 0, z = 0 })
end
