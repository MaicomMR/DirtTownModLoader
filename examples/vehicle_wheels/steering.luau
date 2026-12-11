-- Add [scripts] step = "steering.luau" to a format-2 item with four hubs.
-- It also needs an axis [[control]] named turn, e.g. key = "A / D".
-- Both axles should be on the rigid chassis, with the front axle declared first.
local max_angle = math.rad(35)
local rate = math.rad(70)
local warned = false

function step(dt)
    if not vehicle or not vehicle.wheel_count or not vehicle.wheel_steer or not vehicle.set_wheel_steer then
        if not warned then
            print("Physical steering unavailable: install vehicle_wheels on a supported game build")
            warned = true
        end
        return
    end
    if vehicle.wheel_count() ~= 4 then
        error("This example expects four hubs, front right/left then rear right/left")
    end
    local target = math.clamp(machine.lever("turn"), -1, 1) * max_angle
    local movement = rate * math.clamp(dt, 0, 0.1)
    for hub = 1, 2 do
        local current = vehicle.wheel_steer(hub)
        local angle = math.clamp(current + math.clamp(target - current, -movement, movement), -max_angle, max_angle)
        vehicle.set_wheel_steer(hub, angle)
    end
end
