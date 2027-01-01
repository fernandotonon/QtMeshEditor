#include <gtest/gtest.h>
#include "ImageCaptioner.h"

TEST(ImageCaptionerRepeat, CollapsesLoopingCaption)
{
    QString raw = "troll. tongue out. tongue. tongue. tongue. tongue. tongue. Tongue out.";
    EXPECT_EQ(ImageCaptioner::collapseRepeats(raw), QString("troll, tongue out"));
}

TEST(ImageCaptionerRepeat, KeepsDistinctPhrasesInOrder)
{
    EXPECT_EQ(ImageCaptioner::collapseRepeats("a goblin, green skin, brown leather armor"),
              QString("a goblin, green skin, brown leather armor"));
}

TEST(ImageCaptionerRepeat, CapsPhraseCount)
{
    QString raw;
    for (int i = 0; i < 50; ++i) raw += QString("part%1, ").arg(i);
    EXPECT_EQ(ImageCaptioner::collapseRepeats(raw, 5).count(','), 4);
}

TEST(ImageCaptionerRepeat, EmptyStaysEmpty)
{
    EXPECT_TRUE(ImageCaptioner::collapseRepeats("").isEmpty());
}

TEST(ImageCaptionerRepeat, SubstringOfAnotherWordIsNotRedundant)
{
    EXPECT_EQ(ImageCaptioner::collapseRepeats("a metallic robot, tall, blue eyes"),
              QString("a metallic robot, tall, blue eyes"));
}
