#include <gtest/gtest.h>
#include <graphics/vulkan/VulkanPipeline.h>

using graphics::vulkan::canPersistPipelineCache;

// MoltenVK before 1.4.3 reuses cached shaders that do not fit the pipeline layout any more
TEST(VulkanPipelineCache, IsNotPersistedOnAffectedMoltenVK)
{
	EXPECT_FALSE(canPersistPipelineCache(vk::DriverId::eMoltenvk, 10204));
	EXPECT_FALSE(canPersistPipelineCache(vk::DriverId::eMoltenvk, 10402));
}

TEST(VulkanPipelineCache, IsPersistedOnFixedMoltenVK)
{
	EXPECT_TRUE(canPersistPipelineCache(vk::DriverId::eMoltenvk, 10403));
	EXPECT_TRUE(canPersistPipelineCache(vk::DriverId::eMoltenvk, 10500));
	EXPECT_TRUE(canPersistPipelineCache(vk::DriverId::eMoltenvk, 20000));
}

// The version numbers of other drivers mean something else and must not matter
TEST(VulkanPipelineCache, IsPersistedOnOtherDrivers)
{
	EXPECT_TRUE(canPersistPipelineCache(vk::DriverId::eMesaRadv, 1));
	EXPECT_TRUE(canPersistPipelineCache(vk::DriverId::eNvidiaProprietary, 10402));
	// Drivers without VK_KHR_driver_properties leave the default ID of vulkan.hpp
	EXPECT_TRUE(canPersistPipelineCache(vk::PhysicalDeviceDriverProperties{}.driverID, 10402));
}
